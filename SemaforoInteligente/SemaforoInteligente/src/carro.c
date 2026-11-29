/*
 * carro.c - Threads de carro e controle da população (Membro 2)
 *
 * Mecanismos de SO usados:
 *  - pthread_create (threads detached): uma thread por carro.
 *  - pthread_mutex_t g_mu: protege g_ativos, filas por via, sinal verde e
 *    estatísticas. Evita condição de corrida no limite max_carros (checar e
 *    incrementar é uma operação só) e contagem errada no encerramento.
 *  - pthread_cond_t g_cv (CLOCK_MONOTONIC): espera bloqueante (sem busy
 *    wait) por: sinal verde, fim do tempo de viagem, vaga, contador == 0.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "carro.h"
#include "sensor.h"
#include "contrato_sim.h"

typedef struct { int id; int via; TipoCarro tipo; } DadosCarro;

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cv;
static pthread_once_t  g_once = PTHREAD_ONCE_INIT;

static CarrosCfg g_cfg;
static int g_parando;
static int g_ativos, g_prox_id = 1;
static int g_criados, g_finalizados, g_abortados, g_negados;
static int g_verde[MAX_VIAS];
static int g_aguardando[MAX_VIAS];
static struct timespec g_prox_livre[MAX_VIAS];  /* próximo instante livre/via */

/* O mutex e a cond são estáticos e nunca destruídos: a última thread de
 * carro ainda pode estar saindo de pthread_mutex_unlock quando o main
 * retorna de carros_aguardar_zero(). */
static void once_init(void) { sim_cond_init_mono(&g_cv); }

/* ------------------------------------------------------------------ */
void carros_cfg_de_config(CarrosCfg *cfg)
{
    cfg->max_carros           = sim_int_cfg("max_carros", 12, 1, MAX_CARROS_LIM);
    cfg->num_vias             = sim_int_cfg("num_vias", 2, 1, MAX_VIAS);
    cfg->tempo_aproximacao_ms = sim_int_cfg("tempo_aproximacao_ms", 1500, 0, 60000);
    cfg->tempo_travessia_ms   = sim_int_cfg("tempo_travessia_ms", 800, 0, 60000);
    cfg->headway_ms           = sim_int_cfg("headway_ms", 400, 0, 10000);
    cfg->semente              = (unsigned)sim_int_cfg("semente", 42, 0, 1000000);
}

int carros_init(const CarrosCfg *cfg)
{
    pthread_once(&g_once, once_init);
    if (!cfg || cfg->max_carros < 1 || cfg->max_carros > MAX_CARROS_LIM ||
        cfg->num_vias < 1 || cfg->num_vias > MAX_VIAS ||
        cfg->tempo_aproximacao_ms < 0 || cfg->tempo_travessia_ms < 0 ||
        cfg->headway_ms < 0)
        return -1;

    pthread_mutex_lock(&g_mu);
    if (g_ativos > 0) { pthread_mutex_unlock(&g_mu); return -1; }
    g_cfg = *cfg;
    g_parando = 0;
    g_prox_id = 1;
    g_criados = g_finalizados = g_abortados = g_negados = 0;
    struct timespec agora; sim_agora(&agora);
    for (int v = 0; v < MAX_VIAS; v++) {
        g_verde[v] = 0; g_aguardando[v] = 0; g_prox_livre[v] = agora;
    }
    pthread_mutex_unlock(&g_mu);
    return 0;
}

void carros_destruir(void)
{
    pthread_mutex_lock(&g_mu);
    g_parando = 1;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mu);
}

/* Espera (com g_mu travado) até 'dl' ou até o sistema encerrar.
 * Retorna 1 se o sistema está encerrando, 0 se o prazo venceu. */
static int esperar_ate_locked(const struct timespec *dl)
{
    while (!g_parando) {
        if (pthread_cond_timedwait(&g_cv, &g_mu, dl) == ETIMEDOUT)
            return g_parando;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Thread do carro: ciclo de vida completo                             */
/* ------------------------------------------------------------------ */
static void *carro_thread(void *arg)
{
    DadosCarro d = *(DadosCarro *)arg;
    free(arg);
    int abortado = 0;

    /* jitter determinístico por carro (rand_r é reentrante) */
    unsigned s = g_cfg.semente ^ ((unsigned)d.id * 2654435761u);
    int base = g_cfg.tempo_aproximacao_ms;
    int viagem = base + (base > 1 ? (int)(rand_r(&s) % (unsigned)(base / 2 + 1)) : 0);

    /* 1) APROXIMANDO: espera bloqueante pelo tempo de viagem */
    struct timespec dl; sim_agora(&dl); dl = sim_somar_ms(dl, viagem);
    pthread_mutex_lock(&g_mu);
    if (esperar_ate_locked(&dl)) { abortado = 1; goto fim; }
    g_aguardando[d.via]++;                       /* entra na fila da via */
    pthread_mutex_unlock(&g_mu);

    /* 2) AGUARDANDO: o sensor detecta (fora do lock: publica na fila) */
    logger_registrar("CARRO", "carro #%d chegou a via %d%s", d.id, d.via,
                     d.tipo == CARRO_EMERGENCIA ? " [EMERGENCIA]" : "");
    sensor_detectar(d.via, d.id, d.tipo);        /* falha => segue esperando */

    pthread_mutex_lock(&g_mu);
    while (!g_verde[d.via] && !g_parando)
        pthread_cond_wait(&g_cv, &g_mu);         /* bloqueia até o verde */
    g_aguardando[d.via]--;
    if (g_parando) { abortado = 1; goto fim; }

    /* 3) ATRAVESSANDO: reserva a próxima "janela" da via (headway) */
    struct timespec agora; sim_agora(&agora);
    struct timespec ini = sim_cmp(g_prox_livre[d.via], agora) > 0
                              ? g_prox_livre[d.via] : agora;
    g_prox_livre[d.via] = sim_somar_ms(ini, g_cfg.headway_ms);
    if (esperar_ate_locked(&ini)) { abortado = 1; goto fim; }
    pthread_mutex_unlock(&g_mu);
    logger_registrar("CARRO", "carro #%d atravessando via %d", d.id, d.via);

    struct timespec fimcruz = sim_somar_ms(ini, g_cfg.tempo_travessia_ms);
    pthread_mutex_lock(&g_mu);
    if (esperar_ate_locked(&fimcruz)) { abortado = 1; goto fim; }
    pthread_mutex_unlock(&g_mu);

    /* 4) FINALIZADO: avisa o controlador ANTES de baixar o contador, assim
     *    nenhuma thread usa a fila depois de carros_aguardar_zero(). */
    sim_publicar_evento(EV_CARRO_SAIU, PRIO_BAIXA, d.via, d.id, 0);
    logger_registrar("CARRO", "carro #%d saiu da via %d", d.id, d.via);
    pthread_mutex_lock(&g_mu);

fim:  /* entra com g_mu travado */
    g_ativos--;
    if (abortado) g_abortados++; else g_finalizados++;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mu);
    return NULL;
}

int carro_criar(int via, TipoCarro tipo)
{
    if (tipo != CARRO_NORMAL && tipo != CARRO_EMERGENCIA) return CARRO_ERR_PARAM;

    pthread_mutex_lock(&g_mu);
    if (via < 0 || via >= g_cfg.num_vias) {
        pthread_mutex_unlock(&g_mu); return CARRO_ERR_PARAM;
    }
    if (g_parando) { pthread_mutex_unlock(&g_mu); return CARRO_ERR_PARADO; }
    if (g_ativos >= g_cfg.max_carros) {          /* checa+incrementa atômico */
        g_negados++;
        pthread_mutex_unlock(&g_mu);
        return CARRO_ERR_LIMITE;
    }
    g_ativos++; g_criados++;
    int id = g_prox_id++;
    pthread_mutex_unlock(&g_mu);

    DadosCarro *d = malloc(sizeof *d);
    pthread_attr_t at;
    pthread_t tid;
    int erro = (d == NULL);
    if (!erro) {
        d->id = id; d->via = via; d->tipo = tipo;
        pthread_attr_init(&at);
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        erro = pthread_create(&tid, &at, carro_thread, d) != 0;
        pthread_attr_destroy(&at);
        if (erro) free(d);
    }
    if (erro) {                                   /* desfaz a reserva */
        pthread_mutex_lock(&g_mu);
        g_ativos--; g_criados--;
        pthread_cond_broadcast(&g_cv);
        pthread_mutex_unlock(&g_mu);
        logger_registrar("ERRO", "falha ao criar thread do carro #%d", id);
        return CARRO_ERR_THREAD;
    }
    logger_registrar("CARRO", "carro #%d criado (via %d, %s)", id, via,
                     tipo == CARRO_EMERGENCIA ? "EMERGENCIA" : "normal");
    return id;
}

/* ------------------------------------------------------------------ */
void carros_liberar_via(int via)
{
    if (via < 0 || via >= MAX_VIAS) return;
    pthread_mutex_lock(&g_mu);
    g_verde[via] = 1;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mu);
}

void carros_bloquear_via(int via)
{
    if (via < 0 || via >= MAX_VIAS) return;
    pthread_mutex_lock(&g_mu);
    g_verde[via] = 0;
    pthread_mutex_unlock(&g_mu);
}

int carros_ativos(void)
{
    pthread_mutex_lock(&g_mu); int n = g_ativos; pthread_mutex_unlock(&g_mu);
    return n;
}

int carros_aguardando(int via)
{
    if (via < 0 || via >= MAX_VIAS) return 0;
    pthread_mutex_lock(&g_mu); int n = g_aguardando[via]; pthread_mutex_unlock(&g_mu);
    return n;
}

int carros_num_vias(void)
{
    pthread_mutex_lock(&g_mu); int n = g_cfg.num_vias; pthread_mutex_unlock(&g_mu);
    return n;
}

int carros_max(void)
{
    pthread_mutex_lock(&g_mu); int n = g_cfg.max_carros; pthread_mutex_unlock(&g_mu);
    return n;
}

void carros_estatisticas(CarrosStats *o)
{
    pthread_mutex_lock(&g_mu);
    o->criados = g_criados; o->finalizados = g_finalizados;
    o->abortados = g_abortados; o->negados_limite = g_negados;
    o->ativos = g_ativos;
    pthread_mutex_unlock(&g_mu);
}

const char *carro_estado_str(EstadoCarro e)
{
    switch (e) {
    case CARRO_APROXIMANDO:  return "APROXIMANDO";
    case CARRO_AGUARDANDO:   return "AGUARDANDO";
    case CARRO_ATRAVESSANDO: return "ATRAVESSANDO";
    case CARRO_FINALIZADO:   return "FINALIZADO";
    case CARRO_ABORTADO:     return "ABORTADO";
    }
    return "?";
}

/* ------------------------------------------------------------------ */
int carros_aguardar_vaga(const int *cancelar)
{
    int r = 0;
    pthread_mutex_lock(&g_mu);
    while (!g_parando && g_ativos >= g_cfg.max_carros &&
           !(cancelar && __atomic_load_n(cancelar, __ATOMIC_ACQUIRE)))
        pthread_cond_wait(&g_cv, &g_mu);
    if (g_parando || (cancelar && __atomic_load_n(cancelar, __ATOMIC_ACQUIRE)))
        r = -1;
    pthread_mutex_unlock(&g_mu);
    return r;
}

void carros_notificar(void)
{
    pthread_mutex_lock(&g_mu);
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mu);
}

void carros_encerrar(void)
{
    pthread_mutex_lock(&g_mu);
    g_parando = 1;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mu);
}

int carros_aguardar_zero(int timeout_ms)
{
    struct timespec dl;
    sim_agora(&dl);
    if (timeout_ms >= 0) dl = sim_somar_ms(dl, timeout_ms);
    int r = 0;
    pthread_mutex_lock(&g_mu);
    while (g_ativos > 0) {
        if (timeout_ms < 0) pthread_cond_wait(&g_cv, &g_mu);
        else if (pthread_cond_timedwait(&g_cv, &g_mu, &dl) == ETIMEDOUT) {
            if (g_ativos > 0) r = -1;
            break;
        }
    }
    pthread_mutex_unlock(&g_mu);
    return r;
}
