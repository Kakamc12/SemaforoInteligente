/*
 * estado.h - estado dos semaforos protegido por mutex (intertravamento)
 *
 * Regras garantidas aqui, independentemente de quem chama:
 *  - no maximo UMA via fora do vermelho;
 *  - ciclo obrigatorio: vermelho -> verde -> amarelo -> vermelho;
 *  - pedestre so abre com todas as vias no vermelho, e bloqueia as vias.
 */
#ifndef ESTADO_H
#define ESTADO_H

#include "tipos.h"

int  estado_init(int num_vias);            /* 0 ok, -1 invalido */
int  estado_definir_via(int via, Cor cor); /* 0 ok, -1 recusado */
int  estado_definir_pedestre(int verde);   /* 0 ok, -1 recusado */
void estado_tudo_vermelho(void);           /* sempre permitido  */
void estado_definir_pedido(int pendente);
void estado_definir_fila(int via, int n);
void estado_definir_falha(int via, int falha);
void estado_copiar(EstadoCruzamento *out);
const char *cor_str(Cor c);

#endif /* ESTADO_H */
