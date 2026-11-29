/*
 * cenario.c - Injetor de cenário roteirizado (Membro 2)
 *
 * Uma thread executa o script em tempo real: para cada passo espera
 * (pthread_cond_timedwait, prazo absoluto desde o início) e então age sobre
 * a simulação. A espera é interrompível: cenario_parar() acorda a thread.
 * O script é validado linha a linha; entradas inválidas são rejeitadas e
 * registradas, nunca derrubam o programa.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cenario.h"
#include "carro.h"
#include "sensor.h"
#include "gerador_carros.h"
#include "contrato_sim.h"

typedef enum {
    CMD_CARRO, CMD_RAJADA, CMD_EMERGENCIA, CMD_FALHA, CMD_RESTAURA,
    CMD_PAUSAR, CMD_RETOMAR, CMD_FIM
} Cmd;

typedef struct {
    long      t_ms;
    Cmd       cmd;
    int       via, n;
    TipoCarro tipo;
    int       linha;
} Passo;

static Passo g_passos[CENARIO_MAX_PASSOS];
static int   g_npassos, g_invalidas;

static pthread_mutex_t g_cmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_ccv;
static pthread_once_t  g_conce = PTHREAD_ONCE_INIT;
static pthread_t       g_tid;
static int g_rodando, g_cparando, g_terminou;

static void conce_init(void) { sim_cond_init_mono(&g_ccv); }

/* ------------------------------------------------------------------ */
/* Parser                                                              */
/* ------------------------------------------------------------------ */
static int num(const char *s, long min, long max, long *out)
{
    if (!s) return -1;
    char *e; errno = 0;
    long v = strtol(s, &e, 10);
    if (errno || e == s || *e != '\0' || v < min || v > max) return -1;
    *out = v;
    return 0;
}

/* 0 = passo válido, 1 = linha vazia/comentário, -1 = inválida (msg em err) */
static int parse_linha(char *linha, int nlin, Passo *p, const char **err)
{
    char *hash = strchr(linha, '#');
    if (hash) *hash = '\0';
    char *sp, *tt = strtok_r(linha, " \t\r\n", &sp);
    if (!tt) return 1;

    memset(p, 0, sizeof *p);
    p->linha = nlin;
    long v;
    if (num(tt, 0, 86400000L, &v)) { *err = "tempo invalido (0..86400000 ms)"; return -1; }
    p->t_ms = v;

    char *cmd = strtok_r(NULL, " \t\r\n", &sp);
    if (!cmd) { *err = "comando ausente"; return -1; }
    char *a1 = strtok_r(NULL, " \t\r\n", &sp);
    char *a2 = strtok_r(NULL, " \t\r\n", &sp);
    char *a3 = strtok_r(NULL, " \t\r\n", &sp);
    int nv = carros_num_vias();

    if (!strcmp(cmd, "CARRO") || !strcmp(cmd, "EMERGENCIA") || !strcmp(cmd, "POLICIA") ||
        !strcmp(cmd, "BOMBEIRO")) {
        p->cmd = !strcmp(cmd, "CARRO") ? CMD_CARRO : CMD_EMERGENCIA;
        p->tipo = !strcmp(cmd, "EMERGENCIA") ? CARRO_AMBULANCIA
                : !strcmp(cmd, "POLICIA")    ? CARRO_POLICIA
                : !strcmp(cmd, "BOMBEIRO")   ? CARRO_BOMBEIRO : CARRO_NORMAL;
        if (num(a1, 0, nv - 1, &v)) { *err = "via invalida"; return -1; }
        p->via = (int)v;
        if (a2) {
            if (p->cmd == CMD_CARRO && !strcmp(a2, "EMERG")) p->tipo = CARRO_AMBULANCIA;
            else { *err = "argumento extra desconhecido"; return -1; }
        }
        if (a3) { *err = "argumentos demais"; return -1; }
    } else if (!strcmp(cmd, "RAJADA")) {
        p->cmd = CMD_RAJADA;
        if (num(a1, 0, nv - 1, &v)) { *err = "via invalida"; return -1; }
        p->via = (int)v;
        if (num(a2, 1, 50, &v)) { *err = "quantidade invalida (1..50)"; return -1; }
        p->n = (int)v;
        if (a3) { *err = "argumentos demais"; return -1; }
    } else if (!strcmp(cmd, "FALHA_SENSOR") || !strcmp(cmd, "RESTAURA_SENSOR")) {
        p->cmd = !strcmp(cmd, "FALHA_SENSOR") ? CMD_FALHA : CMD_RESTAURA;
        if (num(a1, 0, nv - 1, &v)) { *err = "via invalida"; return -1; }
        p->via = (int)v;
        if (a2) { *err = "argumentos demais"; return -1; }
    } else if (!strcmp(cmd, "PAUSAR_GERADOR") || !strcmp(cmd, "RETOMAR_GERADOR") ||
               !strcmp(cmd, "FIM")) {
        p->cmd = !strcmp(cmd, "PAUSAR_GERADOR") ? CMD_PAUSAR
               : !strcmp(cmd, "RETOMAR_GERADOR") ? CMD_RETOMAR : CMD_FIM;
        if (a1) { *err = "argumentos demais"; return -1; }
    } else {
        *err = "comando desconhecido";
        return -1;
    }
    return 0;
}

int cenario_carregar(const char *caminho)
{
    pthread_once(&g_conce, conce_init);
    pthread_mutex_lock(&g_cmu);
    int ocupado = g_rodando;
    pthread_mutex_unlock(&g_cmu);
    if (ocupado) return -2;

    g_npassos = 0; g_invalidas = 0;
    FILE *f = caminho ? fopen(caminho, "r") : NULL;
    if (!f) {
        logger_registrar("ERRO", "cenario: nao foi possivel abrir '%s': %s",
                         caminho ? caminho : "(null)", strerror(errno));
        return -1;
    }

    char buf[256];
    int nlin = 0;
    while (fgets(buf, sizeof buf, f)) {
        nlin++;
        if (!strchr(buf, '\n') && !feof(f)) {         /* linha longa demais */
            int c; while ((c = fgetc(f)) != '\n' && c != EOF) {}
            logger_registrar("ERRO", "cenario linha %d: linha longa demais; ignorada", nlin);
            g_invalidas++;
            continue;
        }
        Passo p; const char *err = "";
        int r = parse_linha(buf, nlin, &p, &err);
        if (r == 1) continue;
        if (r < 0) {
            logger_registrar("ERRO", "cenario linha %d: %s; ignorada", nlin, err);
            g_invalidas++;
            continue;
        }
        if (g_npassos >= CENARIO_MAX_PASSOS) {
            logger_registrar("ERRO", "cenario linha %d: limite de %d passos; ignorada",
                             nlin, CENARIO_MAX_PASSOS);
            g_invalidas++;
            continue;
        }
        /* inserção ordenada por tempo (estável) */
        int i = g_npassos++;
        while (i > 0 && g_passos[i - 1].t_ms > p.t_ms) { g_passos[i] = g_passos[i - 1]; i--; }
        g_passos[i] = p;
    }
    fclose(f);
    logger_registrar("INFO", "cenario '%s' carregado: %d passos validos, %d linhas invalidas",
                     caminho, g_npassos, g_invalidas);
    return g_npassos;
}

/* ------------------------------------------------------------------ */
/* Execução                                                            */
/* ------------------------------------------------------------------ */
static void executar(const Passo *p)
{
    switch (p->cmd) {
    case CMD_CARRO:
    case CMD_EMERGENCIA: {
        int r = carro_criar(p->via, p->tipo);
        if (r == CARRO_ERR_LIMITE)
            logger_registrar("WARN", "cenario: limite de carros atingido; carro negado (via %d)", p->via);
        else if (r < 0 && r != CARRO_ERR_PARADO)
            logger_registrar("ERRO", "cenario: carro_criar falhou (%d)", r);
        break;
    }
    case CMD_RAJADA: {
        int ok = 0, neg = 0;
        for (int i = 0; i < p->n; i++) {
            int r = carro_criar(p->via, CARRO_NORMAL);
            if (r > 0) ok++; else if (r == CARRO_ERR_LIMITE) neg++; else break;
        }
        logger_registrar(neg ? "WARN" : "CENARIO",
                         "cenario: rajada de %d carros na via %d -> %d criados, %d negados (limite)",
                         p->n, p->via, ok, neg);
        break;
    }
    case CMD_FALHA:   sensor_definir_falha(p->via, 1); break;
    case CMD_RESTAURA: sensor_definir_falha(p->via, 0); break;
    case CMD_PAUSAR:  gerador_pausar(1); break;
    case CMD_RETOMAR: gerador_pausar(0); break;
    case CMD_FIM:     break;
    }
}

static void *cenario_thread(void *arg)
{
    (void)arg;
    struct timespec t0; sim_agora(&t0);
    int interrompido = 0;

    for (int i = 0; i < g_npassos && !interrompido; i++) {
        struct timespec dl = sim_somar_ms(t0, g_passos[i].t_ms);
        pthread_mutex_lock(&g_cmu);
        while (!g_cparando) {
            if (pthread_cond_timedwait(&g_ccv, &g_cmu, &dl) == ETIMEDOUT) break;
        }
        interrompido = g_cparando;
        pthread_mutex_unlock(&g_cmu);
        if (interrompido) break;

        if (g_passos[i].cmd == CMD_FIM) break;
        logger_registrar("CENARIO", "t=%ldms (linha %d) executando passo", g_passos[i].t_ms,
                         g_passos[i].linha);
        executar(&g_passos[i]);
    }
    if (!interrompido) {
        sim_publicar_evento(EV_FIM_CENARIO, PRIO_NORMAL, -1, 0, 0);
        logger_registrar("CENARIO", "script de cenario concluido");
        pthread_mutex_lock(&g_cmu); g_terminou = 1; pthread_mutex_unlock(&g_cmu);
    }
    return NULL;
}

int cenario_iniciar(void)
{
    pthread_once(&g_conce, conce_init);
    pthread_mutex_lock(&g_cmu);
    if (g_rodando || g_npassos == 0) { pthread_mutex_unlock(&g_cmu); return -1; }
    g_rodando = 1; g_cparando = 0; g_terminou = 0;
    pthread_mutex_unlock(&g_cmu);
    if (pthread_create(&g_tid, NULL, cenario_thread, NULL) != 0) {
        pthread_mutex_lock(&g_cmu); g_rodando = 0; pthread_mutex_unlock(&g_cmu);
        logger_registrar("ERRO", "falha ao criar thread do cenario");
        return -1;
    }
    return 0;
}

void cenario_parar(void)
{
    pthread_mutex_lock(&g_cmu);
    if (!g_rodando) { pthread_mutex_unlock(&g_cmu); return; }
    g_cparando = 1;
    pthread_cond_broadcast(&g_ccv);
    pthread_mutex_unlock(&g_cmu);
    pthread_join(g_tid, NULL);
    pthread_mutex_lock(&g_cmu); g_rodando = 0; pthread_mutex_unlock(&g_cmu);
}

int cenario_terminou(void)
{
    pthread_mutex_lock(&g_cmu); int t = g_terminou; pthread_mutex_unlock(&g_cmu);
    return t;
}

int cenario_passos(void)            { return g_npassos; }
int cenario_linhas_invalidas(void)  { return g_invalidas; }
