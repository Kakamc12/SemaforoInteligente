/*
 * test_simulacao.c - Teste do módulo de simulação (Membro 2).
 *
 * Substitui o controlador por uma thread simples que consome a fila e dá
 * verde às vias, provando que carros, gerador, sensor e cenário cooperam e
 * que o encerramento deixa carros_ativos == 0 (sem threads penduradas).
 */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "carro.h"
#include "sensor.h"
#include "gerador_carros.h"
#include "cenario.h"
#include "stubs_Felipe.h"

static int falhas;
#define CHECA(cond, msg) do { \
    if (cond) printf("  [ OK ] %s\n", msg); \
    else { printf("  [FALHOU] %s\n", msg); falhas++; } } while (0)

/* contadores de eventos vistos pelo "controlador" de teste */
static int c_chegou, c_saiu, c_leitura, c_emerg, c_falha, c_restaura, c_fim;

/* Controlador de teste: espera BLOQUEANTE na fila; emergência tem prioridade
 * (verde imediato na via), leitura periódica escolhe a via com maior fila. */
static void *controlador(void *arg)
{
    (void)arg;
    int fila[MAX_VIAS] = {0};
    EventoSim ev;
    while (stub_fila_receber(&ev) == 0) {
        switch (ev.tipo) {
        case EV_CARRO_CHEGOU: c_chegou++; break;
        case EV_CARRO_SAIU:   c_saiu++;   break;
        case EV_EMERGENCIA:
            c_emerg++;
            for (int v = 0; v < carros_num_vias(); v++)
                v == ev.via ? carros_liberar_via(v) : carros_bloquear_via(v);
            break;
        case EV_FALHA_SENSOR:     c_falha++;    break;
        case EV_SENSOR_RESTAURADO: c_restaura++; break;
        case EV_FIM_CENARIO:      c_fim++;      break;
        case EV_LEITURA_FILA: {
            c_leitura++;
            fila[ev.via] = ev.valor;
            int melhor = 0;
            for (int v = 1; v < carros_num_vias(); v++)
                if (fila[v] > fila[melhor]) melhor = v;
            for (int v = 0; v < carros_num_vias(); v++)
                v == melhor ? carros_liberar_via(v) : carros_bloquear_via(v);
            break;
        }
        }
    }
    return NULL;
}

int main(int argc, char **argv)
{
    const char *log = argc > 1 ? argv[1] : "logs/teste_simulacao.log";
    const char *script = argc > 2 ? argv[2] : "tests/cenario_teste.txt";
    if (stub_logger_abrir(log)) { perror("log"); return 2; }

    printf("== Teste do modulo de simulacao ==\n");

    /* 1) configuração inválida / arquivo inexistente */
    CHECA(carros_init(&(CarrosCfg){0}) == -1, "carros_init rejeita configuracao invalida");
    CHECA(cenario_carregar("nao_existe.txt") == -1, "cenario inexistente retorna erro (sem crash)");

    CarrosCfg cc; carros_cfg_de_config(&cc);
    SensorCfg sc; sensor_cfg_de_config(&sc);
    GeradorCfg gc; gerador_cfg_de_config(&gc);
    CHECA(config_obter_int("valor_fora_da_faixa", 0) == 99999999 &&
          sim_int_cfg("valor_fora_da_faixa", 5, 0, 100) == 5,
          "valor de config fora da faixa cai no padrao");

    CHECA(carros_init(&cc) == 0, "carros_init ok");
    CHECA(carro_criar(9, CARRO_NORMAL) == CARRO_ERR_PARAM, "carro_criar rejeita via invalida");

    /* 2) valida script: 4 linhas inválidas de propósito */
    int passos = cenario_carregar(script);
    CHECA(passos == 9, "script: 9 passos validos");
    CHECA(cenario_linhas_invalidas() == 3, "script: 3 linhas invalidas rejeitadas");

    /* 3) sobe tudo */
    pthread_t ctl;
    pthread_create(&ctl, NULL, controlador, NULL);
    CHECA(sensor_iniciar(&sc) == 0, "sensor_iniciar");
    CHECA(gerador_iniciar(&gc) == 0, "gerador_iniciar");
    CHECA(gerador_iniciar(&gc) == -1, "gerador nao inicia duas vezes");
    CHECA(cenario_iniciar() == 0, "cenario_iniciar");
    CHECA(gerador_definir_intervalo(5) == -1, "intervalo invalido (5 ms) rejeitado");

    /* reativo: leitura forçada logo no início */
    usleep(100 * 1000);
    CHECA(sensor_forcar_leitura() == 0, "sensor_forcar_leitura");

    /* espera o cenário acabar (bloqueio por polling lento, só no teste) */
    for (int i = 0; i < 100 && !cenario_terminou(); i++) usleep(100 * 1000);
    CHECA(cenario_terminou(), "cenario chegou ao fim");
    usleep(500 * 1000);

    CarrosStats st; carros_estatisticas(&st);
    CHECA(st.ativos <= cc.max_carros, "carros_ativos nunca passou de max_carros");
    CHECA(st.negados_limite > 0, "limite max_carros negou carros (excecao exercitada)");

    /* 4) encerramento seguro, na ordem do mini SO */
    cenario_parar();
    gerador_parar();
    carros_encerrar();
    CHECA(carros_aguardar_zero(3000) == 0, "todos os carros terminaram (ativos == 0)");
    sensor_parar();
    stub_fila_fechar();
    pthread_join(ctl, NULL);
    carros_destruir();

    carros_estatisticas(&st);
    printf("\n  criados=%d finalizados=%d abortados=%d negados=%d ativos=%d\n",
           st.criados, st.finalizados, st.abortados, st.negados_limite, st.ativos);
    printf("  eventos: chegou=%d saiu=%d leitura=%d emerg=%d falha=%d restaura=%d fim=%d\n",
           c_chegou, c_saiu, c_leitura, c_emerg, c_falha, c_restaura, c_fim);

    CHECA(st.ativos == 0, "contador carros_ativos == 0 no final");
    CHECA(st.criados == st.finalizados + st.abortados, "criados == finalizados + abortados");
    CHECA(c_saiu == st.finalizados, "um EV_CARRO_SAIU por carro finalizado");
    CHECA(c_emerg >= 1, "controlador recebeu EV_EMERGENCIA (prioridade alta)");
    CHECA(c_falha >= 1 && c_restaura == 1, "falha e restauracao do sensor propagadas");
    CHECA(c_leitura >= 3, "sensor periodico gerou leituras");
    CHECA(c_fim == 1, "EV_FIM_CENARIO publicado uma vez");
    CHECA(st.finalizados > 0, "ao menos um carro completou o ciclo de vida");
    CHECA(sensor_descartados() == 0, "nenhum evento descartado");

    stub_logger_fechar();
    printf("\n%s\n", falhas ? "RESULTADO: FALHOU" : "RESULTADO: TODOS OS TESTES PASSARAM");
    return falhas ? 1 : 0;
}
