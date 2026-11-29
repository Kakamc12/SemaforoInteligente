/*
 * logger.h - log assincrono: thread propria consumindo uma fila de linhas
 *
 * logger_registrar() (contrato_sim.h) so formata e enfileira: quem chama nunca
 * espera o disco. O arquivo e criado com permissao somente para o dono.
 */
#ifndef LOGGER_H
#define LOGGER_H

#include "contrato_sim.h"

int  logger_iniciar(const char *caminho); /* acrescenta ao final; 0 ok, -1 erro */
void logger_encerrar(void);               /* grava o que falta e fecha */

#endif /* LOGGER_H */
