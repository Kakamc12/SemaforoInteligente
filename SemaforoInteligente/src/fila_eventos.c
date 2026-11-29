/* fila_eventos.c - fila com prioridade, mutex e variavel de condicao */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>

#include "fila_eventos.h"

typedef struct {
    EventoSim     ev;
    unsigned long seq; /* ordem de chegada (desempate FIFO) */
} Item;

static Item            g_itens[FILA_CAPACIDADE];
static int             g_n, g_fechada;
static unsigned long   g_seq;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cv;
static pthread_once_t  g_once = PTHREAD_ONCE_INIT;

static void once_init(void) { sim_cond_init_mono(&g_cv); }

void fila_eventos_init(void)
{
    pthread_once(&g_once, once_init);
    pthread_mutex_lock(&g_mu);
    g_n = 0;
    g_fechada = 0;
    g_seq = 0;
    pthread_mutex_unlock(&g_mu);
}

/* 1 se 'a' deve ser atendido antes de 'b' */
static int antes(const Item *a, const Item *b)
{
    if (a->ev.prioridade != b->ev.prioridade) return a->ev.prioridade > b->ev.prioridade;
    return a->seq < b->seq;
}

int fila_eventos_publicar(const EventoSim *ev)
{
    if (!ev) return -1;
    pthread_once(&g_once, once_init);
    pthread_mutex_lock(&g_mu);
    if (g_fechada) {
        pthread_mutex_unlock(&g_mu);
        return -1;
    }
    int pos = g_n;
    if (g_n == FILA_CAPACIDADE) {
        /* cheia: um evento mais urgente toma o lugar do ultimo da fila */
        int pior = 0;
        for (int i = 1; i < g_n; i++)
            if (antes(&g_itens[pior], &g_itens[i])) pior = i;
        if (g_itens[pior].ev.prioridade >= ev->prioridade) {
            pthread_mutex_unlock(&g_mu);
            return -1;
        }
        pos = pior;
    } else {
        g_n++;
    }
    g_itens[pos].ev = *ev;
    g_itens[pos].seq = g_seq++;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mu);
    return 0;
}

int fila_eventos_receber(EventoSim *out, const struct timespec *prazo)
{
    pthread_once(&g_once, once_init);
    pthread_mutex_lock(&g_mu);
    while (g_n == 0 && !g_fechada) {
        if (!prazo) {
            pthread_cond_wait(&g_cv, &g_mu);
        } else if (pthread_cond_timedwait(&g_cv, &g_mu, prazo) == ETIMEDOUT && g_n == 0) {
            pthread_mutex_unlock(&g_mu);
            return FILA_TIMEOUT;
        }
    }
    if (g_n == 0) {
        pthread_mutex_unlock(&g_mu);
        return FILA_FECHADA;
    }
    int melhor = 0;
    for (int i = 1; i < g_n; i++)
        if (antes(&g_itens[i], &g_itens[melhor])) melhor = i;
    *out = g_itens[melhor].ev;
    g_itens[melhor] = g_itens[--g_n];
    pthread_mutex_unlock(&g_mu);
    return FILA_OK;
}

void fila_eventos_fechar(void)
{
    pthread_once(&g_once, once_init);
    pthread_mutex_lock(&g_mu);
    g_fechada = 1;
    pthread_cond_broadcast(&g_cv);
    pthread_mutex_unlock(&g_mu);
}

int fila_eventos_tamanho(void)
{
    pthread_mutex_lock(&g_mu);
    int n = g_n;
    pthread_mutex_unlock(&g_mu);
    return n;
}
