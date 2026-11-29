/*
 * aleatorio.h - tarefa que sorteia os acontecimentos do cruzamento
 *
 * Em instantes aleatorios: pede travessia de pedestre, derruba e restaura o
 * sensor de uma via e varia o fluxo de carros. Ativada por modo_aleatorio=1.
 */
#ifndef ALEATORIO_H
#define ALEATORIO_H

/* Requer sensor e gerador iniciados. 0 ok, -1 erro. */
int  aleatorio_iniciar(unsigned semente);
void aleatorio_parar(void); /* acorda a thread e faz join (idempotente) */

#endif /* ALEATORIO_H */
