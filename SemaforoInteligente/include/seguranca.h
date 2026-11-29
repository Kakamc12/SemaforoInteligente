/* seguranca.h - validacao de tudo o que vem do usuario */
#ifndef SEGURANCA_H
#define SEGURANCA_H

#define SEG_MAX_LINHA 128

/* Inteiro decimal puro dentro de [min,max]. 0 ok, -1 invalido. */
int seguranca_ler_int(const char *texto, int min, int max, int *out);

/* Aceita apenas caminho relativo dentro do projeto: sem "..", sem raiz, sem
 * letra de unidade. 1 = permitido. */
int seguranca_caminho_permitido(const char *caminho);

#endif /* SEGURANCA_H */
