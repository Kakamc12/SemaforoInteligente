/* aleatorio.c - acontecimentos aleatorios (thread temporizada, sem sleep) */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdlib.h>

#include "aleatorio.h"

#include "carro.h"
#include "contrato_sim.h"
#include "gerador_carros.h"
#include "sensor.h"

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cv;
static pthread_once_t  g_once = PTHREAD_ONCE_INIT;
static pthread_t       g_tid;
static int             g_rodando, g_parando;
static unsigned        g_semente;

static void once_init(void) { sim_cond_init_mono(&g_cv); }

/* instante daqui a um tempo sorteado entre min_s e max_s segundos */
static struct timespec daqui_a(int min_s, int max_s)
{
    struct timespec t;
    sim_agora(&t);
    long ms = min_s * 1000L + rand_r(&g_semente) % ((max_s - min_s) * 1000 + 1);
    return sim_somar_ms(t, ms);
}

static struct timespec menor(struct timespec a, struct timespec b)
{
    return sim_cmp(a, b) <= 0 ? a : b;
}

static void *aleatorio_thread(void *arg)
{
    (void)arg;
    struct timespec pedestre = daqui_a(6, 12), sensor = daqui_a(18, 35), fluxo = daqui_a(5, 10);
    int             via_falha = -1;

    pthread_mutex_lock(&g_mu);
    while (!g_parando) {
        struct timespec proximo = menor(pedestre, menor(sensor, fluxo)), agora;
        /* dorme ate o proximo acontecimento; aleatorio_parar() acorda antes */
        if (pthread_cond_timedwait(&g_cv, &g_mu, &proximo) != ETIMEDOUT) continue;
        pthread_mutex_unlock(&g_mu); /* age fora do lock */

        sim_agora(&agora);
        if (sim_cmp(agora, pedestre) >= 0) {
            logger_registrar("ALEAT", "pedestre apertou o botao");
            sim_publicar_evento(EV_PEDESTRE, PRIO_PEDESTRE, -1, 0, 0);
            pedestre = daqui_a(14, 30);
        }
        if (sim_cmp(agora, sensor) >= 0) {
            if (via_falha < 0) {
                via_falha = (int)(rand_r(&g_semente) % (unsigned)carros_num_vias());
                sensor_definir_falha(via_falha, 1);
                sensor = daqui_a(5, 9);
            } else {
                sensor_definir_falha(via_falha, 0);
                via_falha = -1;
                sensor = daqui_a(25, 50);
            }
        }
        if (sim_cmp(agora, fluxo) >= 0) { /* transito ora leve, ora pesado */
            gerador_definir_intervalo(350 + (int)(rand_r(&g_semente) % 900));
            fluxo = daqui_a(8, 16);
        }
        pthread_mutex_lock(&g_mu);
    }
    pthread_mutex_unlock(&g_mu);
    return NULL;
}

int aleatorio_iniciar(unsigned semente)
{
    pthread_once(&g_once, once_init);
    if (g_rodando) return -1;
    g_semente = semente;
    g_parando = 0;
    if (pthread_create(&g_tid, NULL, aleatorio_thread, NULL) != 0) {
        logger_registrar("ERRO", "falha ao criar thread de acontecimentos aleatorios");
        return -1;
    }
    g_rodando = 1;
    logger_registrar("INFO", "modo aleatorio ativado (semente=%u)", semente);
    return 0;
}

void aleatorio_parar(void)
{
    if (!g_rodando) return;
    pthread_mutex_lock(&g_mu);
    g_parando = 1;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mu);
    pthread_join(g_tid, NULL);
    g_rodando = 0;
}
