/* atuador.h - muda as luzes: valida no estado, avisa os carros, loga e desenha */
#ifndef ATUADOR_H
#define ATUADOR_H

#include "tipos.h"

int  atuador_mudar_via(int via, Cor cor); /* 0 ok, -1 recusado */
int  atuador_pedestre(int verde);         /* 0 ok, -1 recusado */
void atuador_tudo_vermelho(void);

#endif /* ATUADOR_H */
