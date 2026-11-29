/* config.c - parser do config.txt + valores padrao e validacao */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"

static const char *const CHAVES[] = {
    "max_carros", "num_vias", "tempo_aproximacao_ms", "tempo_travessia_ms", "headway_ms",
    "intervalo_gerador_ms", "prob_emergencia_pct", "intervalo_sensor_ms", "falha_sensor_pct",
    "semente", "tempo_verde_min_ms", "tempo_verde_max_ms", "tempo_amarelo_ms",
    "tempo_vermelho_total_ms", "tempo_pedestre_ms", "tempo_emergencia_ms", "modo_aleatorio",
};
#define NCHAVES ((int)(sizeof CHAVES / sizeof CHAVES[0]))

static int g_valor[NCHAVES];
static int g_definida[NCHAVES];

static int indice(const char *chave)
{
    for (int i = 0; i < NCHAVES; i++)
        if (!strcmp(CHAVES[i], chave)) return i;
    return -1;
}

static char *aparar(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    char *fim = s + strlen(s);
    while (fim > s && isspace((unsigned char)fim[-1])) *--fim = '\0';
    return s;
}

/* Interpreta "chave=valor"; devolve NULL ou a descricao do erro */
static const char *aplicar(char *linha)
{
    char *igual = strchr(linha, '=');
    if (!igual) return "falta '='";
    *igual = '\0';
    char *chave = aparar(linha), *texto = aparar(igual + 1), *fim;
    int   i = indice(chave);
    if (i < 0) return "chave desconhecida";
    errno = 0;
    long v = strtol(texto, &fim, 10);
    if (fim == texto || *fim || errno || v < INT_MIN || v > INT_MAX)
        return "valor nao e um inteiro valido";
    g_valor[i] = (int)v;
    g_definida[i] = 1;
    return NULL;
}

int config_carregar(const char *caminho)
{
    memset(g_definida, 0, sizeof g_definida);
    FILE *f = caminho ? fopen(caminho, "r") : NULL;
    if (!f) {
        logger_registrar("WARN", "config: nao foi possivel abrir '%s'; usando padroes",
                         caminho ? caminho : "(null)");
        return -1;
    }
    char buf[256];
    int  nlin = 0, invalidas = 0;
    while (fgets(buf, sizeof buf, f)) {
        nlin++;
        const char *erro = NULL;
        if (!strchr(buf, '\n') && !feof(f)) {
            int c;
            while ((c = fgetc(f)) != '\n' && c != EOF) {}
            erro = "linha longa demais";
        } else {
            char *hash = strchr(buf, '#');
            if (hash) *hash = '\0';
            char *linha = aparar(buf);
            if (*linha) erro = aplicar(linha);
        }
        if (erro) {
            logger_registrar("ERRO", "config linha %d: %s; ignorada", nlin, erro);
            invalidas++;
        }
    }
    fclose(f);
    logger_registrar("INFO", "config '%s' carregada (%d linhas invalidas)", caminho, invalidas);
    return invalidas;
}

int config_obter_int(const char *chave, int padrao)
{
    int i = indice(chave);
    return (i >= 0 && g_definida[i]) ? g_valor[i] : padrao;
}
