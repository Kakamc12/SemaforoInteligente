/* janela_x11.c - janela e desenho no Linux (X11 + OpenGL) */
#define _POSIX_C_SOURCE 200809L
#include <GL/gl.h>
#include <GL/glx.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include "janela_x11.h"

static Display   *g_tela;
static Window     g_janela;
static Colormap   g_mapa;
static GLXContext g_gl;
static Atom       g_fechar;
static int        g_largura, g_altura;           /* tamanho atual da janela */
static int        g_base_largura, g_base_altura; /* proporcao da cena       */

static XVisualInfo *escolher_visual(void)
{
    int com_suavizacao[] = {GLX_RGBA, GLX_DOUBLEBUFFER, GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8,
                            GLX_BLUE_SIZE, 8, GLX_SAMPLE_BUFFERS, 1, GLX_SAMPLES, 4, None};
    int simples[] = {GLX_RGBA, GLX_DOUBLEBUFFER, None};
    XVisualInfo *v = glXChooseVisual(g_tela, DefaultScreen(g_tela), com_suavizacao);
    return v ? v : glXChooseVisual(g_tela, DefaultScreen(g_tela), simples);
}

int janela_abrir(const char *titulo, int largura, int altura)
{
    g_tela = XOpenDisplay(NULL);
    if (!g_tela) return -1;
    XVisualInfo *v = escolher_visual();
    if (!v) {
        janela_fechar();
        return -1;
    }
    /* tela baixa (ex.: 1366x768): reduz na mesma proporcao para a cena caber,
     * descontando a barra de titulo e o painel do sistema */
    int disponivel = DisplayHeight(g_tela, v->screen) - 100;
    if (disponivel > 0 && altura > disponivel) {
        largura = largura * disponivel / altura;
        altura = disponivel;
    }
    Window raiz = RootWindow(g_tela, v->screen);
    g_mapa = XCreateColormap(g_tela, raiz, v->visual, AllocNone);
    XSetWindowAttributes atributos = {0};
    atributos.colormap = g_mapa;
    g_janela = XCreateWindow(g_tela, raiz, 0, 0, (unsigned)largura, (unsigned)altura, 0, v->depth,
                             InputOutput, v->visual, CWColormap | CWBorderPixel, &atributos);
    g_gl = glXCreateContext(g_tela, v, NULL, True);
    XFree(v);
    if (!g_gl || !glXMakeCurrent(g_tela, g_janela, g_gl)) {
        janela_fechar();
        return -1;
    }

    /* pode redimensionar, maximizar e minimizar */
    g_base_largura = g_largura = largura;
    g_base_altura = g_altura = altura;
    XSelectInput(g_tela, g_janela, StructureNotifyMask);
    XStoreName(g_tela, g_janela, titulo);
    g_fechar = XInternAtom(g_tela, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(g_tela, g_janela, &g_fechar, 1);
    XMapWindow(g_tela, g_janela);
    return 0;
}

int janela_aberta(void)
{
    while (XPending(g_tela)) {
        XEvent e;
        XNextEvent(g_tela, &e);
        if (e.type == ConfigureNotify) {
            g_largura = e.xconfigure.width;
            g_altura = e.xconfigure.height;
        }
        if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == g_fechar) return 0;
    }
    return 1;
}

void janela_desenhar(const float *vertices, int quantos)
{
    const GLsizei passo = 6 * sizeof(float);

    /* maior area com a proporcao da cena, centralizada; a sobra fica preta */
    int w = g_largura, h = w * g_base_altura / g_base_largura;
    if (h > g_altura) {
        h = g_altura;
        w = h * g_base_largura / g_base_altura;
    }
    glClear(GL_COLOR_BUFFER_BIT);
    glViewport((g_largura - w) / 2, (g_altura - h) / 2, w, h);
    glEnable(GL_BLEND); /* transparencia para sombras e brilhos */
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(2, GL_FLOAT, passo, vertices);
    glColorPointer(4, GL_FLOAT, passo, vertices + 2);
    glDrawArrays(GL_TRIANGLES, 0, quantos);
    glXSwapBuffers(g_tela, g_janela);
}

void janela_fechar(void)
{
    if (!g_tela) return;
    if (g_gl) {
        glXMakeCurrent(g_tela, None, NULL);
        glXDestroyContext(g_tela, g_gl);
    }
    if (g_janela) XDestroyWindow(g_tela, g_janela);
    if (g_mapa) XFreeColormap(g_tela, g_mapa);
    XCloseDisplay(g_tela);
    g_tela = NULL;
    g_gl = NULL;
    g_janela = 0;
    g_mapa = 0;
}
