/* display.c - desenho ANSI do cruzamento */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "display.h"
#include "estado.h"

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static int             g_ligado, g_cores;

void display_init(void)
{
    g_cores = getenv("NO_COLOR") == NULL;
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD  modo;
    /* o console do Windows precisa habilitar ANSI; o do CLion ja interpreta */
    if (GetConsoleMode(h, &modo)) SetConsoleMode(h, modo | 0x0004 /* VT processing */);
#endif
}

void display_ativar(int ligado)
{
    pthread_mutex_lock(&g_mu);
    g_ligado = ligado;
    pthread_mutex_unlock(&g_mu);
}

static void luz(const EstadoCruzamento *e, int v)
{
    if (v >= e->num_vias) {
        printf("   ");
        return;
    }
    static const char *const letra[] = {"R", "A", "V"};
    static const char *const cor[] = {"\x1b[1;31m", "\x1b[1;33m", "\x1b[1;32m"};
    printf("%s(%s)%s", g_cores ? cor[e->cor[v]] : "", letra[e->cor[v]], g_cores ? "\x1b[0m" : "");
}

static void desenhar_locked(void)
{
    EstadoCruzamento e;
    estado_copiar(&e);
    printf("\n          |  v1 ");
    luz(&e, 1);
    printf("  |\n ---------+          +---------\n  v0 ");
    luz(&e, 0);
    printf("                  ");
    luz(&e, 2);
    printf("%s\n ---------+          +---------\n          |  %s", e.num_vias > 2 ? " v2" : "",
           e.num_vias > 3 ? "v3 " : "   ");
    luz(&e, 3);
    printf("  |\n pedestre: %s%s\n", e.pedestre_verde ? "SIGA" : "PARE",
           e.pedestre_pedido ? " (pedido aguardando)" : "");
    for (int v = 0; v < e.num_vias; v++)
        printf(" via %d: %-8s fila=%d%s\n", v, cor_str(e.cor[v]), e.fila[v],
               e.falha[v] ? "  [SENSOR EM FALHA]" : "");
    fflush(stdout);
}

void display_atualizar(void)
{
    pthread_mutex_lock(&g_mu);
    if (g_ligado) desenhar_locked();
    pthread_mutex_unlock(&g_mu);
}

void display_desenhar(void)
{
    pthread_mutex_lock(&g_mu);
    desenhar_locked();
    pthread_mutex_unlock(&g_mu);
}
