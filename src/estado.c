/* estado.c - estado dos semaforos protegido por mutex (intertravamento) */
#define _POSIX_C_SOURCE 200809L
#include <string.h>

#include "estado.h"

static EstadoCruzamento g_e;
static pthread_mutex_t  g_mu = PTHREAD_MUTEX_INITIALIZER;

int estado_init(int num_vias)
{
    if (num_vias < 1 || num_vias > MAX_VIAS) return -1;
    pthread_mutex_lock(&g_mu);
    memset(&g_e, 0, sizeof g_e); /* tudo vermelho */
    g_e.num_vias = num_vias;
    pthread_mutex_unlock(&g_mu);
    return 0;
}

static int permitido_locked(int via, Cor cor)
{
    Cor atual = g_e.cor[via];
    if (cor == atual) return 1;
    switch (cor) {
    case COR_VERDE:
        if (atual != COR_VERMELHO || g_e.pedestre_verde) return 0;
        for (int v = 0; v < g_e.num_vias; v++)
            if (v != via && g_e.cor[v] != COR_VERMELHO) return 0;
        return 1;
    case COR_AMARELO: return atual == COR_VERDE;
    case COR_VERMELHO: return atual == COR_AMARELO;
    }
    return 0;
}

int estado_definir_via(int via, Cor cor)
{
    int r = -1;
    pthread_mutex_lock(&g_mu);
    if (via >= 0 && via < g_e.num_vias && permitido_locked(via, cor)) {
        g_e.cor[via] = cor;
        r = 0;
    }
    pthread_mutex_unlock(&g_mu);
    return r;
}

int estado_definir_pedestre(int verde)
{
    int r = 0;
    pthread_mutex_lock(&g_mu);
    if (verde) {
        for (int v = 0; v < g_e.num_vias; v++)
            if (g_e.cor[v] != COR_VERMELHO) r = -1;
    }
    if (r == 0) g_e.pedestre_verde = (verde != 0);
    pthread_mutex_unlock(&g_mu);
    return r;
}


void estado_tudo_vermelho(void)
{
    pthread_mutex_lock(&g_mu);
    for (int v = 0; v < MAX_VIAS; v++) g_e.cor[v] = COR_VERMELHO;
    g_e.pedestre_verde = 0;
    pthread_mutex_unlock(&g_mu);
}

void estado_definir_pedido(int pendente)
{
    pthread_mutex_lock(&g_mu);
    g_e.pedestre_pedido = (pendente != 0);
    pthread_mutex_unlock(&g_mu);
}

void estado_definir_fila(int via, int n)
{
    pthread_mutex_lock(&g_mu);
    if (via >= 0 && via < g_e.num_vias) g_e.fila[via] = n < 0 ? 0 : n;
    pthread_mutex_unlock(&g_mu);
}

void estado_definir_falha(int via, int falha)
{
    pthread_mutex_lock(&g_mu);
    if (via >= 0 && via < g_e.num_vias) g_e.falha[via] = (falha != 0);
    pthread_mutex_unlock(&g_mu);
}

void estado_copiar(EstadoCruzamento *out)
{
    pthread_mutex_lock(&g_mu);
    *out = g_e;
    pthread_mutex_unlock(&g_mu);
}

const char *cor_str(Cor c)
{
    switch (c) {
    case COR_VERMELHO: return "VERMELHO";
    case COR_AMARELO: return "AMARELO";
    case COR_VERDE: return "VERDE";
    }
    return "?";
}
