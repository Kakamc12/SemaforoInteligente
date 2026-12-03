/*
 * janela_x11.h - janela e desenho no Linux (X11 + OpenGL)
 *
 * Recebe os mesmos triangulos que o Direct3D recebe no Windows: por vertice,
 * x, y ja em coordenadas de -1 a 1, seguidos de r, g, b, a (6 floats).
 */
#ifndef JANELA_X11_H
#define JANELA_X11_H

/* 0 ok, -1 se nao houver servidor grafico ou OpenGL. Se a tela for baixa, a
 * janela abre menor que o pedido, na mesma proporcao. */
int  janela_abrir(const char *titulo, int largura, int altura);
/* Trata os eventos; 0 quando o usuario fechou a janela. */
int  janela_aberta(void);
void janela_desenhar(const float *vertices, int quantos);
void janela_fechar(void);

#endif /* JANELA_X11_H */
