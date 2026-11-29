/* logger.c - thread de log com fila propria */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "logger.h"

#define LOG_CAP   512
#define LOG_LINHA 320

static char            g_fila[LOG_CAP][LOG_LINHA];
static int             g_ini, g_n, g_aberto, g_fechando, g_perdidas;
static FILE           *g_arq;
static pthread_t       g_tid;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cv = PTHREAD_COND_INITIALIZER;

/* Permissao restrita ao dono (medida de seguranca). No Windows o CRT so
 * distingue leitura/escrita; o acesso por usuario vem das ACLs da pasta. */
static FILE *abrir_restrito(const char *caminho)
{
#ifdef _WIN32
    int fd = _open(caminho, _O_WRONLY | _O_CREAT | _O_APPEND | _O_TEXT, _S_IREAD | _S_IWRITE);
    if (fd < 0) return NULL;
    FILE *f = _fdopen(fd, "a");
    if (!f) _close(fd);
#else
    int flags = O_WRONLY | O_CREAT | O_APPEND;
#ifdef O_NOFOLLOW
    flags |= O_NOFOLLOW; /* nao segue link simbolico plantado no caminho */
#endif
    int fd = open(caminho, flags, S_IRUSR | S_IWUSR);
    if (fd < 0) return NULL;
    fchmod(fd, S_IRUSR | S_IWUSR); /* corrige arquivo que ja existia */
    FILE *f = fdopen(fd, "a");
    if (!f) close(fd);
#endif
    return f;
}

static void *logger_thread(void *arg)
{
    (void)arg;
    char linha[LOG_LINHA];
    pthread_mutex_lock(&g_mu);
    for (;;) {
        while (g_n == 0 && !g_fechando) pthread_cond_wait(&g_cv, &g_mu);
        if (g_n == 0) break;
        memcpy(linha, g_fila[g_ini], sizeof linha);
        g_ini = (g_ini + 1) % LOG_CAP;
        g_n--;
        int esvaziou = (g_n == 0);
        pthread_mutex_unlock(&g_mu); /* escreve fora do lock */
        fputs(linha, g_arq);
        if (esvaziou) fflush(g_arq);
        pthread_mutex_lock(&g_mu);
    }
    pthread_mutex_unlock(&g_mu);
    return NULL;
}

int logger_iniciar(const char *caminho)
{
    if (g_aberto || !caminho) return -1;
    g_arq = abrir_restrito(caminho);
    if (!g_arq) return -1;
    g_ini = g_n = g_fechando = g_perdidas = 0;
    if (pthread_create(&g_tid, NULL, logger_thread, NULL) != 0) {
        fclose(g_arq);
        return -1;
    }
    pthread_mutex_lock(&g_mu);
    g_aberto = 1;
    pthread_mutex_unlock(&g_mu);
    return 0;
}

void logger_registrar(const char *tipo, const char *fmt, ...)
{
    char    msg[256], linha[LOG_LINHA], hora[32];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    /* entrada do usuario nao pode forjar linhas no log */
    for (char *p = msg; *p; p++)
        if ((unsigned char)*p < 0x20 || *p == 0x7f) *p = '?';

    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    time_t    seg = ts.tv_sec;
    struct tm tmv;
    localtime_r(&seg, &tmv);
    strftime(hora, sizeof hora, "%Y-%m-%d %H:%M:%S", &tmv);
    snprintf(linha, sizeof linha, "[%s.%03ld] [%-7s] %s\n", hora, ts.tv_nsec / 1000000L, tipo, msg);

    pthread_mutex_lock(&g_mu);
    if (g_aberto) {
        if (g_n == LOG_CAP) {
            g_perdidas++;
        } else {
            memcpy(g_fila[(g_ini + g_n) % LOG_CAP], linha, sizeof linha);
            g_n++;
            pthread_cond_signal(&g_cv);
        }
    }
    pthread_mutex_unlock(&g_mu);
}

void logger_encerrar(void)
{
    pthread_mutex_lock(&g_mu);
    if (!g_aberto) {
        pthread_mutex_unlock(&g_mu);
        return;
    }
    g_aberto = 0;
    g_fechando = 1;
    pthread_cond_signal(&g_cv);
    pthread_mutex_unlock(&g_mu);
    pthread_join(g_tid, NULL);
    if (g_perdidas) fprintf(g_arq, "[logger] %d linhas descartadas\n", g_perdidas);
    fclose(g_arq);
    g_arq = NULL;
}
