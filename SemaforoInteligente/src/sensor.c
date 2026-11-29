/*
 * sensor.c - Sensores simulados (Membro 2)
 *
 * Mecanismos de SO usados:
 *  - Thread periódica com prazo absoluto (pthread_cond_timedwait em
 *    CLOCK_MONOTONIC): sem deriva e sem busy wait.
 *  - Mesma thread é REATIVA: sensor_forcar_leitura() levanta uma flag e dá
 *    pthread_cond_signal, acordando a leitura imediatamente.
 *  - Mutex g_smu protege as flags (parar, forçar, falha por via).
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "sensor.h"
#include "contrato_sim.h"

static pthread_mutex_t g_smu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_scv;
static pthread_once_t  g_sonce = PTHREAD_ONCE_INIT;
static pthread_t       g_tid;

static SensorCfg g_cfg;
static int g_rodando, g_parando, g_forcar;
static int g_falha[MAX_VIAS];
static int g_leituras;
static int g_descartados;   /* acesso atômico */

static void sonce_init(void) { sim_cond_init_mono(&g_scv); }

void sensor_cfg_de_config(SensorCfg *c)
{
    c->intervalo_ms = sim_int_cfg("intervalo_sensor_ms", 500, 20, 60000);
    c->falha_pct    = sim_int_cfg("falha_sensor_pct", 0, 0, 100);
    c->semente      = (unsigned)sim_int_cfg("semente", 42, 0, 1000000);
}

/* ------------------------------------------------------------------ */
void sim_publicar_evento(TipoEventoSim tipo, int prio, int via,
                         int carro_id, int valor)
{
    EventoSim ev;
    memset(&ev, 0, sizeof ev);
    ev.tipo = tipo; ev.prioridade = prio; ev.via = via;
    ev.carro_id = carro_id; ev.valor = valor;
    clock_gettime(CLOCK_REALTIME, &ev.ts);
    if (fila_eventos_publicar(&ev) != 0) {
        __atomic_fetch_add(&g_descartados, 1, __ATOMIC_RELAXED);
        logger_registrar("WARN", "fila de eventos cheia/fechada: evento %d da via %d descartado",
                         (int)tipo, via);
    }
}

/* valor = tipo; a fila atende primeiro o mais urgente */
static void publicar_emergencia(int via, int carro_id, TipoCarro tipo)
{
    sim_publicar_evento(EV_EMERGENCIA, PRIO_ALTA + carro_urgencia(tipo) - 1, via, carro_id,
                        (int)tipo);
}

void sensor_anunciar_emergencia(int via, int carro_id, TipoCarro tipo)
{
    logger_registrar("SENSOR", "SIRENE: %s se aproximando (carro #%d, via %d)",
                     carro_tipo_str(tipo), carro_id, via);
    publicar_emergencia(via, carro_id, tipo);
}

int sensor_detectar(int via, int carro_id, TipoCarro tipo)
{
    if (via < 0 || via >= carros_num_vias()) return SENSOR_ERR;

    pthread_mutex_lock(&g_smu);
    int forcada = g_falha[via];
    int pct = g_cfg.falha_pct;
    unsigned seed = g_cfg.semente;
    pthread_mutex_unlock(&g_smu);

    unsigned s = seed ^ ((unsigned)carro_id * 40503u);
    if (!forcada && pct > 0 && (int)(rand_r(&s) % 100) < pct) forcada = 1;

    if (forcada) {
        logger_registrar("SENSOR", "FALHA na deteccao do carro #%d (via %d)", carro_id, via);
        sim_publicar_evento(EV_FALHA_SENSOR, PRIO_ALTA, via, carro_id, 0);
        return SENSOR_FALHA;
    }
    if (tipo != CARRO_NORMAL) {
        logger_registrar("SENSOR", "EMERGENCIA detectada: %s (carro #%d, via %d)",
                         carro_tipo_str(tipo), carro_id, via);
        publicar_emergencia(via, carro_id, tipo);
    } else {
        sim_publicar_evento(EV_CARRO_CHEGOU, PRIO_NORMAL, via, carro_id, 1);
    }
    return SENSOR_OK;
}

/* ------------------------------------------------------------------ */
static void ler_filas(const int *falha, int forcada)
{
    int nv = carros_num_vias();
    if (forcada) logger_registrar("SENSOR", "leitura FORCADA das filas");
    for (int v = 0; v < nv; v++) {
        if (falha[v]) {
            sim_publicar_evento(EV_FALHA_SENSOR, PRIO_ALTA, v, 0, 0);
        } else {
            sim_publicar_evento(EV_LEITURA_FILA, PRIO_BAIXA, v, 0, carros_aguardando(v));
        }
    }
}

static void *sensor_thread(void *arg)
{
    (void)arg;
    struct timespec prox;
    sim_agora(&prox);
    prox = sim_somar_ms(prox, g_cfg.intervalo_ms);

    pthread_mutex_lock(&g_smu);
    while (!g_parando) {
        int r = 0;
        while (!g_parando && !g_forcar && r != ETIMEDOUT)
            r = pthread_cond_timedwait(&g_scv, &g_smu, &prox);
        if (g_parando) break;

        int forcada = (r != ETIMEDOUT) && g_forcar;
        g_forcar = 0;
        if (r == ETIMEDOUT) {                    /* leitura periódica */
            struct timespec agora; sim_agora(&agora);
            prox = sim_somar_ms(prox, g_cfg.intervalo_ms);
            if (sim_cmp(prox, agora) <= 0)       /* atrasou demais: realinha */
                prox = sim_somar_ms(agora, g_cfg.intervalo_ms);
        }
        int falha[MAX_VIAS];
        memcpy(falha, g_falha, sizeof falha);
        g_leituras++;

        pthread_mutex_unlock(&g_smu);            /* publica fora do lock */
        ler_filas(falha, forcada);
        pthread_mutex_lock(&g_smu);
    }
    pthread_mutex_unlock(&g_smu);
    return NULL;
}

int sensor_iniciar(const SensorCfg *cfg)
{
    pthread_once(&g_sonce, sonce_init);
    if (!cfg || cfg->intervalo_ms < 1 || cfg->falha_pct < 0 || cfg->falha_pct > 100)
        return -1;
    pthread_mutex_lock(&g_smu);
    if (g_rodando) { pthread_mutex_unlock(&g_smu); return -1; }
    g_cfg = *cfg;
    g_parando = 0; g_forcar = 0; g_leituras = 0;
    memset(g_falha, 0, sizeof g_falha);
    g_descartados = 0;
    g_rodando = 1;
    pthread_mutex_unlock(&g_smu);
    if (pthread_create(&g_tid, NULL, sensor_thread, NULL) != 0) {
        pthread_mutex_lock(&g_smu); g_rodando = 0; pthread_mutex_unlock(&g_smu);
        logger_registrar("ERRO", "falha ao criar thread do sensor");
        return -1;
    }
    logger_registrar("INFO", "sensor iniciado (periodo=%d ms, falha=%d%%)",
                     cfg->intervalo_ms, cfg->falha_pct);
    return 0;
}

void sensor_parar(void)
{
    pthread_mutex_lock(&g_smu);
    if (!g_rodando) { pthread_mutex_unlock(&g_smu); return; }
    g_parando = 1;
    pthread_cond_signal(&g_scv);
    pthread_mutex_unlock(&g_smu);
    pthread_join(g_tid, NULL);
    pthread_mutex_lock(&g_smu); g_rodando = 0; pthread_mutex_unlock(&g_smu);
    logger_registrar("INFO", "sensor encerrado");
}

int sensor_forcar_leitura(void)
{
    pthread_mutex_lock(&g_smu);
    if (!g_rodando || g_parando) { pthread_mutex_unlock(&g_smu); return -1; }
    g_forcar = 1;
    pthread_cond_signal(&g_scv);
    pthread_mutex_unlock(&g_smu);
    return 0;
}

int sensor_definir_falha(int via, int ativa)
{
    if (via < 0 || via >= carros_num_vias()) return SENSOR_ERR;
    pthread_mutex_lock(&g_smu);
    int mudou = (g_falha[via] != (ativa != 0));
    g_falha[via] = (ativa != 0);
    pthread_mutex_unlock(&g_smu);
    if (mudou) {
        if (ativa) {
            logger_registrar("SENSOR", "falha INJETADA no sensor da via %d", via);
            sim_publicar_evento(EV_FALHA_SENSOR, PRIO_ALTA, via, 0, 0);
        } else {
            logger_registrar("SENSOR", "sensor da via %d RESTAURADO", via);
            sim_publicar_evento(EV_SENSOR_RESTAURADO, PRIO_NORMAL, via, 0, 0);
        }
    }
    return SENSOR_OK;
}

int sensor_leituras(void)
{
    pthread_mutex_lock(&g_smu); int n = g_leituras; pthread_mutex_unlock(&g_smu);
    return n;
}

int sensor_descartados(void)
{
    return __atomic_load_n(&g_descartados, __ATOMIC_RELAXED);
}
