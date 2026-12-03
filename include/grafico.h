/*
 * grafico.h - cena grafica do cruzamento (Direct3D 11 no Windows, OpenGL no Linux)
 *
 * Sem controles: o trafego e aleatorio; a cena e o painel lateral so refletem o
 * estado da simulacao. Pedidos de pedestre, falhas de sensor e variacao do
 * fluxo sao sorteados em aleatorio.c.
 */
#ifndef GRAFICO_H
#define GRAFICO_H

/* Abre a janela e desenha ate ela ser fechada. 0 ok, -1 se nao abrir. */
int grafico_executar(void);

#endif /* GRAFICO_H */
