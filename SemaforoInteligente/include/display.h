/* display.h - desenho ANSI do cruzamento */
#ifndef DISPLAY_H
#define DISPLAY_H

void display_init(void);
void display_ativar(int ligado); /* desenho automatico a cada mudanca */
void display_atualizar(void);    /* desenha se estiver ligado */
void display_desenhar(void);     /* desenha sempre */

#endif /* DISPLAY_H */
