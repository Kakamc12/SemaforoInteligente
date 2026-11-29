/* seguranca.c - validacao de comandos, vias e parametros */
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "seguranca.h"

int seguranca_ler_int(const char *texto, int min, int max, int *out)
{
    if (!texto || !*texto) return -1;
    char *fim;
    errno = 0;
    long v = strtol(texto, &fim, 10);
    if (errno || fim == texto || *fim || v < min || v > max) return -1;
    *out = (int)v;
    return 0;
}

int seguranca_caminho_permitido(const char *caminho)
{
    if (!caminho || !*caminho || strlen(caminho) >= SEG_MAX_LINHA) return 0;
    if (caminho[0] == '/' || caminho[0] == '\\' || strstr(caminho, "..")) return 0;
    /* lista de caracteres permitidos (':' fica de fora: letra de unidade) */
    for (const char *p = caminho; *p; p++)
        if (!isalnum((unsigned char)*p) && !strchr("_-./\\", *p)) return 0;
    return 1;
}
