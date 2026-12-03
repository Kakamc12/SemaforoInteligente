/* cli.c - menu e comandos do usuario */
#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cli.h"

#include "carro.h"
#include "cenario.h"
#include "controlador.h"
#include "display.h"
#include "estado.h"
#include "gerador_carros.h"
#include "seguranca.h"
#include "sensor.h"

static volatile sig_atomic_t g_interrompido;

void cli_interromper(void) { g_interrompido = 1; }

int cli_interrompido(void) { return g_interrompido != 0; }

void cli_ajuda(void)
{
    puts("=== Ver o estado ===\n"
         "  status              estado atual, desenho e contadores\n"
         "  desenho on|off      desenho automatico\n"
         "=== Comandos ===\n"
         "  carro <via>         cria um carro\n"
         "  ambulancia <via>    emergencia (tambem: emergencia <via>)\n"
         "  policia <via>       viatura de policia\n"
         "  bombeiro <via>      caminhao de bombeiros (maior prioridade)\n"
         "  rajada <via> <n>    cria n carros (1..50)\n"
         "  pedestre            pede a travessia de pedestres\n"
         "  falha <via>         injeta falha no sensor\n"
         "  restaura <via>      restaura o sensor\n"
         "  ler                 forca leitura dos sensores\n"
         "  pausar | retomar    gerador de carros\n"
         "  intervalo <ms>      periodo do gerador (50..60000)\n"
         "  cenario <arquivo>   executa um script de cenario\n"
         "  esperar <ms>        aguarda (para roteiros, 0..60000)\n"
         "  ajuda               mostra esta lista\n"
         "=== Encerrar ===\n"
         "  sair                finaliza as tarefas e libera os recursos");
}

static void status(void)
{
    CarrosStats      c;
    ControladorStats k;
    carros_estatisticas(&c);
    controlador_estatisticas(&k);

    EstadoCruzamento e;
    estado_copiar(&e);
    int aberta = -1, falhas = 0;
    for (int v = 0; v < e.num_vias; v++) {
        if (e.cor[v] != COR_VERMELHO) aberta = v;
        falhas += e.falha[v];
    }
    if (aberta >= 0) printf("\nESTADO: VIA %d %s", aberta, cor_str(e.cor[aberta]));
    else printf("\nESTADO: %s", e.pedestre_verde ? "PEDESTRES ATRAVESSANDO" : "VERMELHO TOTAL");
    printf(" | pedestre %s | sensores em falha: %d | vagas livres: %d\n",
           e.pedestre_pedido ? "AGUARDANDO" : e.pedestre_verde ? "SIGA" : "PARE", falhas,
           carros_max() - c.ativos);
    display_desenhar();
    printf(" carros: ativos=%d criados=%d finalizados=%d negados=%d\n", c.ativos, c.criados,
           c.finalizados, c.negados_limite);
    printf(" controlador: eventos=%d trocas=%d pedestres=%d emergencias=%d\n", k.eventos, k.trocas,
           k.pedestres, k.emergencias);
}

static void criar(int via, TipoCarro tipo, int n)
{
    int ok = 0, erro = 0;
    for (int i = 0; i < n; i++) {
        int r = carro_criar(via, tipo);
        if (r > 0) ok++;
        else erro = r;
    }
    printf("%d carro(s) criado(s) na via %d%s\n", ok, via,
           !erro ? "" : erro == CARRO_ERR_LIMITE ? " (limite max_carros atingido)" : " (falha ao criar)");
}

static void rodar_cenario(const char *arquivo)
{
    if (!seguranca_caminho_permitido(arquivo)) {
        logger_registrar("WARN", "cli: caminho de cenario recusado: %s", arquivo);
        puts("caminho recusado: use um caminho relativo, sem \"..\"");
        return;
    }
    if (cenario_terminou()) cenario_parar(); /* libera o anterior */
    int n = cenario_carregar(arquivo);
    if (n == -2) puts("ja existe um cenario em execucao");
    else if (n <= 0 || cenario_iniciar() != 0) puts("nao foi possivel iniciar o cenario (ver log)");
    else printf("cenario iniciado: %d passos, %d linhas invalidas\n", n, cenario_linhas_invalidas());
}

static int e_um_de(const char *cmd, const char *const *lista)
{
    for (; *lista; lista++)
        if (!strcmp(cmd, *lista)) return 1;
    return 0;
}

/* Valida e executa; devolve NULL ou o motivo da recusa */
static const char *despachar(const char *cmd, const char *a1, const char *a2)
{
    static const char *const COM_VIA[] = {"carro",    "emergencia", "ambulancia", "policia", "bombeiro",
                                          "rajada",   "falha",      "restaura",   NULL};
    static const char *const COM_ARG[] = {"intervalo", "cenario", "desenho", "esperar", NULL};
    int via = 0, n = 0;
    int usa_via = e_um_de(cmd, COM_VIA);

    if ((a1 && !usa_via && !e_um_de(cmd, COM_ARG)) || (a2 && strcmp(cmd, "rajada")))
        return "argumentos demais";
    if (usa_via && seguranca_ler_int(a1, 0, carros_num_vias() - 1, &via)) return "via invalida";

    if (!strcmp(cmd, "ajuda")) cli_ajuda();
    else if (!strcmp(cmd, "status")) status();
    else if (!strcmp(cmd, "carro")) criar(via, CARRO_NORMAL, 1);
    else if (!strcmp(cmd, "emergencia") || !strcmp(cmd, "ambulancia")) criar(via, CARRO_AMBULANCIA, 1);
    else if (!strcmp(cmd, "policia")) criar(via, CARRO_POLICIA, 1);
    else if (!strcmp(cmd, "bombeiro")) criar(via, CARRO_BOMBEIRO, 1);
    else if (!strcmp(cmd, "rajada")) {
        if (seguranca_ler_int(a2, 1, 50, &n)) return "quantidade invalida (1..50)";
        criar(via, CARRO_NORMAL, n);
    } else if (!strcmp(cmd, "pedestre")) {
        sim_publicar_evento(EV_PEDESTRE, PRIO_PEDESTRE, -1, 0, 0);
        puts("pedido de pedestre enviado");
    } else if (!strcmp(cmd, "falha")) sensor_definir_falha(via, 1);
    else if (!strcmp(cmd, "restaura")) sensor_definir_falha(via, 0);
    else if (!strcmp(cmd, "ler")) sensor_forcar_leitura();
    else if (!strcmp(cmd, "pausar")) gerador_pausar(1);
    else if (!strcmp(cmd, "retomar")) gerador_pausar(0);
    else if (!strcmp(cmd, "intervalo")) {
        if (seguranca_ler_int(a1, 50, 60000, &n)) return "intervalo invalido (50..60000 ms)";
        gerador_definir_intervalo(n);
    } else if (!strcmp(cmd, "cenario")) {
        if (!a1) return "informe o arquivo";
        rodar_cenario(a1);
    } else if (!strcmp(cmd, "desenho")) {
        if (!a1 || (strcmp(a1, "on") && strcmp(a1, "off"))) return "use: desenho on|off";
        display_ativar(!strcmp(a1, "on"));
    } else if (!strcmp(cmd, "esperar")) {
        if (seguranca_ler_int(a1, 0, 60000, &n)) return "tempo invalido (0..60000 ms)";
        struct timespec t = {n / 1000, (n % 1000) * 1000000L};
        nanosleep(&t, NULL);
    } else {
        return "comando desconhecido (digite ajuda)";
    }
    return NULL;
}

int cli_executar(char *linha)
{
    char *sp;
    char *cmd = strtok_r(linha, " \t\r\n", &sp);
    if (!cmd) return 0;
    char *a1 = strtok_r(NULL, " \t\r\n", &sp);
    char *a2 = strtok_r(NULL, " \t\r\n", &sp);
    char *a3 = strtok_r(NULL, " \t\r\n", &sp);
    /* todo comando recebido fica registrado (requisito do log) */
    logger_registrar("COMANDO", "%s%s%s%s%s", cmd, a1 ? " " : "", a1 ? a1 : "", a2 ? " " : "",
                     a2 ? a2 : "");
    if (!strcmp(cmd, "sair") && !a1) return 1;

    const char *erro = a3 ? "argumentos demais" : despachar(cmd, a1, a2);
    if (erro) {
        puts(erro);
        logger_registrar("WARN", "cli: comando '%s' rejeitado: %s", cmd, erro);
    }
    return 0;
}

void cli_executar_laco(void)
{
    char buf[SEG_MAX_LINHA];
    cli_ajuda();
    while (!g_interrompido) {
        printf("> ");
        fflush(stdout);
        if (!fgets(buf, sizeof buf, stdin)) break;
        if (!strchr(buf, '\n') && !feof(stdin)) {
            int c;
            while ((c = getchar()) != '\n' && c != EOF) {}
            puts("linha longa demais; ignorada");
            logger_registrar("WARN", "cli: linha longa demais rejeitada");
            continue;
        }
        if (cli_executar(buf)) break;
    }
}
