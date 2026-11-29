/*
 * stubs_Felipe.c - Implementações MÍNIMAS das dependências (fila, logger,
 * config) apenas para testar o módulo de simulação isoladamente.
 * No projeto final, valem fila_eventos.c / logger.c / config.c dos colegas.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <pthread.h>

#include "contrato_sim.h"
#include "stubs_Felipe.h"

/* ---------------- fila FIFO limitada (mutex + condvar) ---------------- */
#define CAP 1024
static EventoSim g_q[CAP];
static int g_ini, g_n, g_fechada;
static pthread_mutex_t g_qmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_qcv = PTHREAD_COND_INITIALIZER;

int fila_eventos_publicar(const EventoSim *ev)
{
    pthread_mutex_lock(&g_qmu);
    if (g_fechada || g_n == CAP) { pthread_mutex_unlock(&g_qmu); return -1; }
    g_q[(g_ini + g_n++) % CAP] = *ev;
    pthread_cond_signal(&g_qcv);
    pthread_mutex_unlock(&g_qmu);
    return 0;
}

int stub_fila_receber(EventoSim *out)       /* bloqueante; -1 = fechada e vazia */
{
    pthread_mutex_lock(&g_qmu);
    while (g_n == 0 && !g_fechada) pthread_cond_wait(&g_qcv, &g_qmu);
    if (g_n == 0) { pthread_mutex_unlock(&g_qmu); return -1; }
    *out = g_q[g_ini]; g_ini = (g_ini + 1) % CAP; g_n--;
    pthread_mutex_unlock(&g_qmu);
    return 0;
}

void stub_fila_fechar(void)
{
    pthread_mutex_lock(&g_qmu);
    g_fechada = 1;
    pthread_cond_broadcast(&g_qcv);
    pthread_mutex_unlock(&g_qmu);
}

/* ---------------- logger em arquivo ---------------- */
static FILE *g_log;
static pthread_mutex_t g_lmu = PTHREAD_MUTEX_INITIALIZER;

int stub_logger_abrir(const char *caminho)
{
    g_log = fopen(caminho, "w");
    return g_log ? 0 : -1;
}

void stub_logger_fechar(void)
{
    pthread_mutex_lock(&g_lmu);
    if (g_log) fclose(g_log);
    g_log = NULL;
    pthread_mutex_unlock(&g_lmu);
}

void logger_registrar(const char *tipo, const char *fmt, ...)
{
    char hora[32];
    struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tmv; localtime_r(&ts.tv_sec, &tmv);
    size_t n = strftime(hora, sizeof hora, "%Y-%m-%d %H:%M:%S", &tmv);
    snprintf(hora + n, sizeof hora - n, ".%03ld", ts.tv_nsec / 1000000L);

    char msg[256];
    va_list ap; va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);

    pthread_mutex_lock(&g_lmu);
    if (g_log) { fprintf(g_log, "[%s] [%-7s] %s\n", hora, tipo, msg); fflush(g_log); }
    pthread_mutex_unlock(&g_lmu);
}

/* ---------------- config: tabela fixa ---------------- */
static const struct { const char *k; int v; } g_cfg[] = {
    {"max_carros", 10}, {"num_vias", 2}, {"tempo_aproximacao_ms", 300},
    {"tempo_travessia_ms", 150}, {"headway_ms", 100},
    {"intervalo_gerador_ms", 250}, {"intervalo_sensor_ms", 200},
    {"prob_emergencia_pct", 10}, {"falha_sensor_pct", 5},
    {"semente", 7}, {"valor_fora_da_faixa", 99999999},
};

int config_obter_int(const char *chave, int padrao)
{
    for (size_t i = 0; i < sizeof g_cfg / sizeof g_cfg[0]; i++)
        if (!strcmp(g_cfg[i].k, chave)) return g_cfg[i].v;
    return padrao;
}
