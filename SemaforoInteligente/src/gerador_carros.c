/*
 * gerador_carros.c - Gerador periódico de carros (Membro 2)
 *
 * Tarefa periódica (produtor): a cada intervalo_ms cria um carro.
 *  - Prazo absoluto em CLOCK_MONOTONIC => período estável, sem deriva.
 *  - Espera com pthread_cond_timedwait => dá para pausar, mudar o período
 *    ou encerrar imediatamente, sem busy wait nem sleep() longo.
 *  - Sistema cheio (max_carros): bloqueia em carros_aguardar_vaga() até
 *    algum carro terminar (controle do contador carros_ativos).
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdlib.h>

#include "gerador_carros.h"
#include "carro.h"
#include "contrato_sim.h"

#define INTERVALO_MIN_MS 50
#define INTERVALO_MAX_MS 60000

static pthread_mutex_t g_gmu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_gcv;
static pthread_once_t  g_gonce = PTHREAD_ONCE_INIT;
static pthread_t       g_tid;

static GeradorCfg g_cfg;
static int g_rodando, g_pausado, g_total;
static int g_gparando;      /* lido também por carros_aguardar_vaga (atômico) */
static int g_intervalo;

static void gonce_init(void) { sim_cond_init_mono(&g_gcv); }

void gerador_cfg_de_config(GeradorCfg *c)
{
    c->intervalo_ms        = sim_int_cfg("intervalo_gerador_ms", 700,
                                         INTERVALO_MIN_MS, INTERVALO_MAX_MS);
    c->prob_emergencia_pct = sim_int_cfg("prob_emergencia_pct", 5, 0, 100);
    c->semente             = (unsigned)sim_int_cfg("semente", 42, 0, 1000000);
}

static void *gerador_thread(void *arg)
{
    (void)arg;
    unsigned seed = g_cfg.semente;
    int avisou_cheio = 0;

    struct timespec prox;
    sim_agora(&prox);
    pthread_mutex_lock(&g_gmu);
    prox = sim_somar_ms(prox, g_intervalo);

    for (;;) {
        /* espera o próximo disparo (ou pausa/parada) */
        while (!g_gparando) {
            if (g_pausado) {
                pthread_cond_wait(&g_gcv, &g_gmu);
                sim_agora(&prox);
                prox = sim_somar_ms(prox, g_intervalo);
                continue;
            }
            if (pthread_cond_timedwait(&g_gcv, &g_gmu, &prox) == ETIMEDOUT)
                break;
        }
        if (g_gparando) break;
        int intervalo = g_intervalo;
        pthread_mutex_unlock(&g_gmu);

        /* sistema cheio: bloqueia até haver vaga */
        if (carros_ativos() >= carros_max()) {
            if (!avisou_cheio)
                logger_registrar("WARN", "gerador: limite de %d carros atingido; aguardando vaga",
                                 carros_max());
            avisou_cheio = 1;
            if (carros_aguardar_vaga(&g_gparando) != 0) { pthread_mutex_lock(&g_gmu); break; }
        }
        avisou_cheio = 0;

        int nv = carros_num_vias();
        int via = (int)(rand_r(&seed) % (unsigned)nv);
        TipoCarro tipo = CARRO_NORMAL;
        if ((int)(rand_r(&seed) % 100) < g_cfg.prob_emergencia_pct)
            tipo = (TipoCarro)(CARRO_AMBULANCIA + rand_r(&seed) % 3);
        int id = carro_criar(via, tipo);

        pthread_mutex_lock(&g_gmu);
        if (id > 0) g_total++;
        else if (id == CARRO_ERR_PARADO) break;
        /* CARRO_ERR_LIMITE aqui = corrida com outro produtor: tenta no próximo ciclo */

        struct timespec agora; sim_agora(&agora);
        prox = sim_somar_ms(prox, intervalo);
        if (sim_cmp(prox, agora) <= 0)           /* ficou bloqueado: realinha */
            prox = sim_somar_ms(agora, intervalo);
    }
    pthread_mutex_unlock(&g_gmu);
    return NULL;
}

int gerador_iniciar(const GeradorCfg *cfg)
{
    pthread_once(&g_gonce, gonce_init);
    if (!cfg || cfg->intervalo_ms < INTERVALO_MIN_MS ||
        cfg->intervalo_ms > INTERVALO_MAX_MS ||
        cfg->prob_emergencia_pct < 0 || cfg->prob_emergencia_pct > 100)
        return -1;
    pthread_mutex_lock(&g_gmu);
    if (g_rodando) { pthread_mutex_unlock(&g_gmu); return -1; }
    g_cfg = *cfg; g_intervalo = cfg->intervalo_ms;
    g_pausado = 0; g_total = 0;
    __atomic_store_n(&g_gparando, 0, __ATOMIC_RELEASE);
    g_rodando = 1;
    pthread_mutex_unlock(&g_gmu);
    if (pthread_create(&g_tid, NULL, gerador_thread, NULL) != 0) {
        pthread_mutex_lock(&g_gmu); g_rodando = 0; pthread_mutex_unlock(&g_gmu);
        logger_registrar("ERRO", "falha ao criar thread do gerador");
        return -1;
    }
    logger_registrar("INFO", "gerador iniciado (periodo=%d ms, emergencia=%d%%)",
                     cfg->intervalo_ms, cfg->prob_emergencia_pct);
    return 0;
}

void gerador_parar(void)
{
    pthread_mutex_lock(&g_gmu);
    if (!g_rodando) { pthread_mutex_unlock(&g_gmu); return; }
    __atomic_store_n(&g_gparando, 1, __ATOMIC_RELEASE);
    pthread_cond_signal(&g_gcv);
    pthread_mutex_unlock(&g_gmu);
    carros_notificar();               /* solta o gerador se estiver esperando vaga */
    pthread_join(g_tid, NULL);
    pthread_mutex_lock(&g_gmu); g_rodando = 0; pthread_mutex_unlock(&g_gmu);
    logger_registrar("INFO", "gerador encerrado (%d carros gerados)", g_total);
}

int gerador_pausar(int pausar)
{
    pthread_mutex_lock(&g_gmu);
    if (!g_rodando) { pthread_mutex_unlock(&g_gmu); return -1; }
    int mudou = (g_pausado != (pausar != 0));
    g_pausado = (pausar != 0);
    pthread_cond_signal(&g_gcv);
    pthread_mutex_unlock(&g_gmu);
    if (mudou) logger_registrar("INFO", "gerador %s", pausar ? "PAUSADO" : "RETOMADO");
    return 0;
}

int gerador_definir_intervalo(int ms)
{
    if (ms < INTERVALO_MIN_MS || ms > INTERVALO_MAX_MS) {
        logger_registrar("ERRO", "intervalo do gerador invalido: %d (faixa %d..%d)",
                         ms, INTERVALO_MIN_MS, INTERVALO_MAX_MS);
        return -1;
    }
    pthread_mutex_lock(&g_gmu);
    g_intervalo = ms;
    pthread_mutex_unlock(&g_gmu);
    logger_registrar("INFO", "intervalo do gerador alterado para %d ms", ms);
    return 0;
}

int gerador_total(void)
{
    pthread_mutex_lock(&g_gmu); int n = g_total; pthread_mutex_unlock(&g_gmu);
    return n;
}
