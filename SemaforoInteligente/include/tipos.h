/* tipos.h - tipos compartilhados entre controlador, estado, atuador e display */
#ifndef TIPOS_H
#define TIPOS_H

#include "carro.h"        /* MAX_VIAS */
#include "contrato_sim.h" /* EventoSim, prioridades */

typedef enum { COR_VERMELHO = 0, COR_AMARELO, COR_VERDE } Cor;

/* Copia consistente do estado do cruzamento (ver estado_copiar) */
typedef struct {
    int num_vias;
    Cor cor[MAX_VIAS];
    int pedestre_verde;
    int pedestre_pedido; /* botao apertado, aguardando a vez */
    int fila[MAX_VIAS];  /* tamanho da fila segundo os sensores */
    int falha[MAX_VIAS]; /* 1 = sensor da via em falha          */
} EstadoCruzamento;

#endif /* TIPOS_H */
