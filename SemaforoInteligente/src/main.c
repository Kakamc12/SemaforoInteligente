/* main.c - cria recursos, sobe as threads, encerra com seguranca
 *
 * Uso: semaforo [--config ARQ] [--log ARQ] [--cenario ARQ]
 */
#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "aleatorio.h"
#include "carro.h"
#include "cenario.h"
#include "cli.h"
#include "config.h"
#include "controlador.h"
#include "display.h"
#include "estado.h"
#include "fila_eventos.h"
#include "gerador_carros.h"
#ifdef SEMAFORO_GRAFICO
#include "grafico.h"
#endif
#include "logger.h"
#include "sensor.h"

static void ao_sinal(int sig)
{
    (void)sig;
    cli_interromper();
}

static int existe(const char *caminho)
{
    FILE *f = fopen(caminho, "r");
    if (f) fclose(f);
    return f != NULL;
}

int main(int argc, char **argv)
{
    /* o CLion executa dentro da pasta de build: procura o projeto um nivel acima */
    int         acima = !existe("config/config.txt") && existe("../config/config.txt");
    const char *config = acima ? "../config/config.txt" : "config/config.txt";
    const char *log = acima ? "../logs/log.txt" : "logs/log.txt";
    const char *cenario = NULL;

    for (int i = 1; i < argc; i += 2) {
        if (i + 1 < argc && !strcmp(argv[i], "--config")) config = argv[i + 1];
        else if (i + 1 < argc && !strcmp(argv[i], "--log")) log = argv[i + 1];
        else if (i + 1 < argc && !strcmp(argv[i], "--cenario")) cenario = argv[i + 1];
        else {
            fprintf(stderr, "uso: %s [--config ARQ] [--log ARQ] [--cenario ARQ]\n", argv[0]);
            return 2;
        }
    }

#ifdef _WIN32
    signal(SIGINT, ao_sinal);
#else
    /* as threads herdam o bloqueio: so a principal recebe SIGINT/SIGTERM, e
     * sem SA_RESTART o fgets e interrompido para o encerramento ordenado */
    sigset_t sinais;
    sigemptyset(&sinais);
    sigaddset(&sinais, SIGINT);
    sigaddset(&sinais, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &sinais, NULL);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = ao_sinal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
#endif

    if (logger_iniciar(log) != 0)
        fprintf(stderr, "aviso: nao foi possivel abrir o log '%s'; seguindo sem log\n", log);
    logger_registrar("INFO", "=== semaforo inteligente iniciado ===");
    if (config_carregar(config) != 0)
        fprintf(stderr, "aviso: problemas em '%s' (ver log); padroes usados no que faltar\n", config);

    int            saida = 1;
    CarrosCfg      cc;
    SensorCfg      sc;
    GeradorCfg     gc;
    ControladorCfg kc;
    carros_cfg_de_config(&cc);
    sensor_cfg_de_config(&sc);
    gerador_cfg_de_config(&gc);
    controlador_cfg_de_config(&kc);

    int      aleatorio = sim_int_cfg("modo_aleatorio", 0, 0, 1);
    unsigned semente = (unsigned)sim_int_cfg("semente", 42, 0, 1000000);
#ifdef SEMAFORO_GRAFICO
    /* cena automatica: cruzamento completo, sempre aleatoria */
    cc.num_vias = MAX_VIAS;
    cc.max_carros = 24;
    gc.prob_emergencia_pct = 10;
    aleatorio = 1;
    semente = 0;
#endif
    if (semente == 0) semente = (unsigned)(time(NULL) % 1000000) + 1; /* nova a cada execucao */
    cc.semente = sc.semente = gc.semente = semente;

    fila_eventos_init();
    if (carros_init(&cc) != 0 || estado_init(cc.num_vias) != 0) {
        fprintf(stderr, "erro: configuracao invalida\n");
        goto fim;
    }
    display_init();
#ifndef SEMAFORO_GRAFICO
    display_ativar(1);
#endif
    if (controlador_iniciar(&kc) != 0 || sensor_iniciar(&sc) != 0 || gerador_iniciar(&gc) != 0) {
        fprintf(stderr, "erro: nao foi possivel criar as threads (ver log)\n");
        goto encerrar;
    }
    if (aleatorio && aleatorio_iniciar(semente) != 0)
        fprintf(stderr, "aviso: modo aleatorio nao iniciado (ver log)\n");
    if (cenario && (cenario_carregar(cenario) <= 0 || cenario_iniciar() != 0))
        fprintf(stderr, "aviso: cenario '%s' nao iniciado (ver log)\n", cenario);

#ifndef _WIN32
    pthread_sigmask(SIG_UNBLOCK, &sinais, NULL);
#endif
#ifdef SEMAFORO_GRAFICO
    saida = grafico_executar() != 0; /* roda ate a janela ser fechada */
#else
    cli_executar_laco();
    saida = 0;
#endif

encerrar:
    /* ordem: produtores -> carros -> sensor -> controlador -> logger */
#ifndef SEMAFORO_GRAFICO
    puts("\nencerrando...");
#endif
    aleatorio_parar();
    cenario_parar();
    gerador_parar();
    carros_encerrar();
    if (carros_aguardar_zero(5000) != 0) {
        logger_registrar("ERRO", "encerramento: %d carros nao terminaram", carros_ativos());
        saida = 1;
    }
    sensor_parar();
    controlador_parar();
    CarrosStats st;
    carros_estatisticas(&st);
    logger_registrar("INFO", "resumo: criados=%d finalizados=%d abortados=%d negados=%d ativos=%d",
                     st.criados, st.finalizados, st.abortados, st.negados_limite, st.ativos);
#ifndef SEMAFORO_GRAFICO
    printf("carros: criados=%d finalizados=%d abortados=%d ativos=%d\n", st.criados, st.finalizados,
           st.abortados, st.ativos);
#endif
    carros_destruir();
fim:
    logger_registrar("INFO", "=== encerrado ===");
    logger_encerrar();
    return saida;
}
