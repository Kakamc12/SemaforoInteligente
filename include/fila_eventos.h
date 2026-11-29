/*
 * fila_eventos.h - fila limitada com prioridade (mutex + variavel de condicao)
 *
 * Ordem de atendimento: maior prioridade primeiro; na mesma prioridade, FIFO.
 * fila_eventos_publicar() esta declarada em contrato_sim.h.
 */
#ifndef FILA_EVENTOS_H
#define FILA_EVENTOS_H

#include "contrato_sim.h"

#define FILA_CAPACIDADE 256

#define FILA_OK       0
#define FILA_TIMEOUT  1
#define FILA_FECHADA (-1)

void fila_eventos_init(void); /* esvazia e reabre a fila */

/* Bloqueia ate haver evento, o prazo vencer (relogio SIM_CLOCK; NULL = sem
 * prazo) ou a fila ser fechada e esvaziada. Devolve FILA_*. */
int fila_eventos_receber(EventoSim *out, const struct timespec *prazo);

void fila_eventos_fechar(void); /* recusa novos eventos e acorda quem espera */
int  fila_eventos_tamanho(void);

#endif /* FILA_EVENTOS_H */
