/* grafico.c - cena do cruzamento e painel de estatisticas (sem controles) */
#ifdef _WIN32
#define COBJMACROS
#include <windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>
#else
#define _POSIX_C_SOURCE 200809L
#include <time.h>
#endif
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "grafico.h"
#ifndef _WIN32
#include "cli.h"
#include "janela_x11.h"
#include "logger.h"
#endif

#include "carro.h"
#include "contrato_sim.h"
#include "controlador.h"
#include "estado.h"
#include "fila_eventos.h"
#include "fonte.h"
#include "sensor.h"

#define LADO       800 /* cena quadrada, a esquerda     */
#define PAINEL     320 /* largura do painel, a direita  */
#define LARGURA    (LADO + PAINEL)
#define MEIO       400.0f
#define MAX_VERT   300000
#define MAX_VIS    128
#define BORDA      90.0f  /* centro do cruzamento -> posicao s = 0         */
#define FAIXA      40.0f  /* meio da pista, a direita do eixo              */
#define CORREDOR   20.0f  /* por onde a emergencia passa                   */
#define ENCOSTADO  60.0f  /* carro comum dando passagem                    */
#define PARADA     36.0f  /* s do primeiro carro da fila                   */
#define FOLGA      10.0f  /* distancia entre um carro parado e o seguinte  */
#define VELOC      340.0f /* pixels por segundo ao atravessar              */
#define PI         3.14159265f

#ifndef _WIN32
/* nomes do Windows usados pela cena */
typedef unsigned           UINT;
typedef unsigned long long ULONGLONG;

static ULONGLONG GetTickCount64(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (ULONGLONG)t.tv_sec * 1000u + (ULONGLONG)t.tv_nsec / 1000000u;
}
#endif

typedef struct { float x, y, r, g, b, a; } Vertice;
typedef struct { float r, g, b, a; } Rgba;

/* carro desenhado: continua na tela depois que a thread dele termina */
typedef struct {
    int       id, via, modelo, usado, saindo, parado, visto;
    float     s;    /* distancia ate a linha (negativa = ja passou)   */
    float     lado; /* deslocamento lateral a partir do eixo da rua   */
} Visual;

enum { SEDAN, HATCH, SUV, PICAPE, ESPORTIVO, TAXI, CAMINHAO, ONIBUS, AMBULANCIA, POLICIA, BOMBEIRO };
static const struct { float comp, larg; } MODELOS[] = {{48, 27}, {40, 26}, {50, 30}, {56, 29},
                                                       {47, 28}, {48, 27}, {72, 30}, {86, 31},
                                                       {56, 30}, {50, 28}, {84, 32}};

static unsigned embaralhar(int id) { return ((unsigned)id * 2654435761u) >> 8; }

/* o mesmo id sempre gera o mesmo veiculo; caminhao e onibus sao mais raros */
static int modelo_de(int id, TipoCarro tipo)
{
    static const int SORTE[16] = {SEDAN,     SEDAN,     SEDAN, HATCH,  HATCH,  HATCH,    SUV,   SUV,
                                  PICAPE,    PICAPE,    ESPORTIVO,     ESPORTIVO,       TAXI,  TAXI,
                                  CAMINHAO,  ONIBUS};
    switch (tipo) {
    case CARRO_AMBULANCIA: return AMBULANCIA;
    case CARRO_POLICIA: return POLICIA;
    case CARRO_BOMBEIRO: return BOMBEIRO;
    default: return SORTE[embaralhar(id) % 16];
    }
}

#ifdef _WIN32
static ID3D11Device           *g_dev;
static ID3D11DeviceContext    *g_ctx;
static IDXGISwapChain         *g_swap;
static ID3D11RenderTargetView *g_alvo;
static ID3D11VertexShader     *g_vs;
static ID3D11PixelShader      *g_ps;
static ID3D11InputLayout      *g_layout;
static ID3D11Buffer           *g_vb;
static ID3D11BlendState       *g_mistura;
static ID3D11RasterizerState  *g_raster;
#endif

static Vertice g_v[MAX_VERT];
static UINT    g_nv, g_nfundo; /* o cenario fixo e montado uma unica vez */
static Visual  g_vis[MAX_VIS];

#ifdef _WIN32
static const char HLSL[] =
    "struct V { float2 p : POSITION; float4 c : COLOR; };\n"
    "struct P { float4 p : SV_POSITION; float4 c : COLOR; };\n"
    "P vs(V v) { P o; o.p = float4(v.p, 0, 1); o.c = v.c; return o; }\n"
    "float4 ps(P i) : SV_TARGET { return i.c; }\n";
#endif

/* ------------------------------------------------------------------ */
/* Primitivas (pixels, origem no canto superior esquerdo)              */
/* ------------------------------------------------------------------ */
static Rgba cor(int hex, float a)
{
    Rgba c = {((hex >> 16) & 255) / 255.0f, ((hex >> 8) & 255) / 255.0f, (hex & 255) / 255.0f, a};
    return c;
}

static void vertice(float x, float y, Rgba c)
{
    if (g_nv >= MAX_VERT) return;
    Vertice v = {x / (LARGURA / 2.0f) - 1.0f, 1.0f - y / MEIO, c.r, c.g, c.b, c.a};
    g_v[g_nv++] = v;
}

static void quad(const float *x, const float *y, Rgba c)
{
    static const int ordem[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; i++) vertice(x[ordem[i]], y[ordem[i]], c);
}

static void retangulo(float x, float y, float w, float h, Rgba c)
{
    float px[4] = {x, x + w, x + w, x}, py[4] = {y, y, y + h, y + h};
    quad(px, py, c);
}

/* disco com a borda podendo ter outra transparencia (brilhos e sombras) */
static void disco(float cx, float cy, float raio, Rgba centro, Rgba borda)
{
    for (int i = 0; i < 18; i++) {
        float a = i * PI / 9.0f, b = (i + 1) * PI / 9.0f;
        vertice(cx, cy, centro);
        vertice(cx + cosf(a) * raio, cy + sinf(a) * raio, borda);
        vertice(cx + cosf(b) * raio, cy + sinf(b) * raio, borda);
    }
}

static void bola(float cx, float cy, float raio, Rgba c) { disco(cx, cy, raio, c, c); }

static void brilho(float cx, float cy, float raio, Rgba c)
{
    Rgba fora = c;
    fora.a = 0.0f;
    disco(cx, cy, raio, c, fora);
}

static void arredondado(float x, float y, float w, float h, float r, Rgba c)
{
    retangulo(x + r, y, w - 2 * r, h, c);
    retangulo(x, y + r, r, h - 2 * r, c);
    retangulo(x + w - r, y + r, r, h - 2 * r, c);
    const float cx[4] = {x + r, x + w - r, x + w - r, x + r};
    const float cy[4] = {y + r, y + r, y + h - r, y + h - r};
    for (int k = 0; k < 4; k++) {
        float inicio = PI + k * PI / 2;
        for (int i = 0; i < 4; i++) {
            float a = inicio + i * PI / 8, b = inicio + (i + 1) * PI / 8;
            vertice(cx[k], cy[k], c);
            vertice(cx[k] + cosf(a) * r, cy[k] + sinf(a) * r, c);
            vertice(cx[k] + cosf(b) * r, cy[k] + sinf(b) * r, c);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Cenario fixo                                                        */
/* ------------------------------------------------------------------ */
static unsigned g_ruido = 12345;

static float acaso(float min, float max) /* so para a textura do cenario */
{
    g_ruido = g_ruido * 1103515245u + 12345u;
    return min + (max - min) * ((g_ruido >> 16) & 0x7fff) / 32767.0f;
}

static void arvore(float x, float y, float r)
{
    brilho(x + 8, y + 10, r * 1.35f, cor(0x000000, 0.55f));
    bola(x, y, r, cor(0x1f5a2c, 1));
    bola(x - r * 0.25f, y - r * 0.22f, r * 0.72f, cor(0x2f7a3a, 1));
    bola(x - r * 0.38f, y - r * 0.36f, r * 0.36f, cor(0x4c9a4a, 1));
}

static void predio(float x, float y, float w, float h, int teto)
{
    arredondado(x + 10, y + 12, w, h, 5, cor(0x000000, 0.30f));
    arredondado(x, y, w, h, 5, cor(0x6d625a, 1));
    arredondado(x + 6, y + 6, w - 12, h - 12, 4, cor(teto, 1));
    for (float i = x + 18; i + 22 < x + w - 8; i += 34) { /* claraboias */
        retangulo(i, y + 20, 20, 14, cor(0x9fc4d8, 1));
        retangulo(i + 9, y + 20, 2, 14, cor(0x5f7f92, 1));
    }
    retangulo(x + w - 46, y + h - 40, 28, 22, cor(0xb9bdc1, 1)); /* ar condicionado */
    bola(x + w - 32, y + h - 29, 7, cor(0x555a60, 1));
}

static void montar_fundo(void)
{
    g_nv = 0;
    retangulo(0, 0, LADO, LADO, cor(0x3f7d3d, 1));
    for (int i = 0; i < 2600; i++) /* tufos de grama */
        retangulo(acaso(0, LADO), acaso(0, LADO), 2, 3, cor(i % 2 ? 0x4f9047 : 0x336a34, 0.8f));

    retangulo(0, MEIO - 108, LADO, 216, cor(0xb6b2a8, 1)); /* calcadas */
    retangulo(MEIO - 108, 0, 216, LADO, cor(0xb6b2a8, 1));
    for (float p = 0; p < LADO; p += 22) { /* juntas das placas */
        retangulo(p, MEIO - 108, 1, 216, cor(0x8f8b83, 0.7f));
        retangulo(MEIO - 108, p, 216, 1, cor(0x8f8b83, 0.7f));
    }
    retangulo(0, MEIO - 84, LADO, 168, cor(0xd7d4cc, 1)); /* meio-fio */
    retangulo(MEIO - 84, 0, 168, LADO, cor(0xd7d4cc, 1));
    retangulo(0, MEIO - 80, LADO, 160, cor(0x383b40, 1)); /* asfalto */
    retangulo(MEIO - 80, 0, 160, LADO, cor(0x383b40, 1));
    for (int i = 0; i < 2200; i++) {
        float a = acaso(0, LADO), b = acaso(MEIO - 80, MEIO + 78);
        Rgba  c = cor(i % 2 ? 0x4a4e54 : 0x2b2e32, 0.7f);
        if (i % 4 < 2) retangulo(a, b, 2, 2, c);
        else retangulo(b, a, 2, 2, c);
    }

    const Rgba tinta = cor(0xe9e9e4, 0.92f), amarela = cor(0xf2c230, 1);
    for (int lado = 0; lado < 2; lado++) { /* faixa dupla amarela */
        float d = lado ? 2.0f : -5.0f;
        retangulo(0, MEIO + d, MEIO - 122, 3, amarela);
        retangulo(MEIO + 122, MEIO + d, MEIO - 122, 3, amarela);
        retangulo(MEIO + d, 0, 3, MEIO - 122, amarela);
        retangulo(MEIO + d, MEIO + 122, 3, MEIO - 122, amarela);
    }
    for (float p = -74; p < 74; p += 21) { /* faixas de pedestre */
        retangulo(MEIO - 114, MEIO + p + 4, 24, 11, tinta);
        retangulo(MEIO + 90, MEIO + p + 4, 24, 11, tinta);
        retangulo(MEIO + p + 4, MEIO - 114, 11, 24, tinta);
        retangulo(MEIO + p + 4, MEIO + 90, 11, 24, tinta);
    }
    retangulo(MEIO - 124, MEIO + 4, 6, 76, tinta); /* linhas de retencao */
    retangulo(MEIO - 80, MEIO - 124, 76, 6, tinta);
    retangulo(MEIO + 118, MEIO - 80, 6, 76, tinta);
    retangulo(MEIO + 4, MEIO + 118, 76, 6, tinta);

    predio(34, 40, 170, 130, 0xa0503f);
    predio(56, 200, 120, 70, 0x8c8f96);
    predio(590, 34, 168, 112, 0x58708c);
    predio(44, 560, 132, 180, 0xb08a52);
    predio(566, 576, 190, 150, 0x8a5f7d);
    static const float ARV[][3] = {{238, 70, 24}, {240, 150, 18},  {244, 232, 22}, {116, 244, 14},
                                   {560, 190, 22}, {640, 218, 28}, {730, 196, 20}, {730, 262, 16},
                                   {548, 80, 18},  {240, 560, 20}, {232, 642, 28}, {236, 736, 22},
                                   {92, 524, 17},  {548, 548, 15}, {550, 760, 21}, {778, 540, 19},
                                   {24, 250, 20},  {200, 770, 18}};
    for (size_t i = 0; i < sizeof ARV / sizeof ARV[0]; i++) arvore(ARV[i][0], ARV[i][1], ARV[i][2]);
    g_nfundo = g_nv;
}

/* ------------------------------------------------------------------ */
/* Carros                                                              */
/* ------------------------------------------------------------------ */
/* sentido (dx,dy) de cada via: 0 do oeste, 1 do norte, 2 do leste, 3 do sul */
static const float DIR[MAX_VIAS][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};

/* ponto no referencial do carro: u = da frente para tras, w = lateral */
static void ponto(const Visual *c, float u, float w, float *x, float *y)
{
    float dx = DIR[c->via][0], dy = DIR[c->via][1];
    float longe = BORDA + c->s + u, lado = c->lado + w;
    *x = MEIO - dx * longe - dy * lado;
    *y = MEIO - dy * longe + dx * lado;
}

static void peca(const Visual *c, float u, float w, float comp, float larg, float raio, Rgba tom)
{
    float x1, y1, x2, y2;
    ponto(c, u, w - larg / 2, &x1, &y1);
    ponto(c, u + comp, w + larg / 2, &x2, &y2);
    arredondado(fminf(x1, x2), fminf(y1, y2), fabsf(x2 - x1), fabsf(y2 - y1), raio, tom);
}

/* mistura a cor com branco (f > 0) ou preto (f < 0) */
static Rgba tom(int hex, float f)
{
    Rgba  c = cor(hex, 1);
    float alvo = f > 0 ? 1.0f : 0.0f, k = fabsf(f);
    c.r += (alvo - c.r) * k;
    c.g += (alvo - c.g) * k;
    c.b += (alvo - c.b) * k;
    return c;
}

static void vertice_carro(const Visual *c, float u, float w, Rgba t)
{
    float x, y;
    ponto(c, u, w, &x, &y);
    vertice(x, y, t);
}

/* casco de cantos arredondados; cor clara no meio e escura na borda da volume */
static void casco(const Visual *c, float u0, float u1, float meia, float rf, float rt, Rgba miolo,
                  Rgba borda)
{
    const float cu[4] = {u0 + rf, u1 - rt, u1 - rt, u0 + rf};
    const float cw[4] = {-meia + rf, -meia + rt, meia - rt, meia - rf};
    const float raio[4] = {rf, rt, rt, rf};
    float       pu[24], pw[24];
    int         n = 0;
    for (int k = 0; k < 4; k++)
        for (int i = 0; i < 6; i++) {
            float a = PI + k * PI / 2 + i * PI / 10;
            pu[n] = cu[k] + cosf(a) * raio[k];
            pw[n++] = cw[k] + sinf(a) * raio[k];
        }
    for (int i = 0; i < n; i++) {
        vertice_carro(c, (u0 + u1) / 2, 0, miolo);
        vertice_carro(c, pu[i], pw[i], borda);
        vertice_carro(c, pu[(i + 1) % n], pw[(i + 1) % n], borda);
    }
}

/* vidro trapezoidal, com reflexo na metade esquerda */
static void vidro(const Visual *c, float ua, float meia_a, float ub, float meia_b)
{
    const float u[6] = {ua, ub, ub, ua, ub, ua};
    const float w[6] = {-meia_a, -meia_b, meia_b, -meia_a, meia_b, meia_a};
    for (int i = 0; i < 6; i++)
        vertice_carro(c, u[i], w[i], cor(w[i] < 0 ? 0x4f7394 : 0x121d29, 1));
}

static void teto(const Visual *c, float u0, float u1, float meia, int tinta)
{
    casco(c, u0, u1, meia, 4, 4, tom(tinta, 0.35f), tom(tinta, -0.05f));
}

/* meia largura ao longo do carro (t: 0 = frente, 1 = traseira) */
static float perfil(float t, float nariz, float cauda)
{
    if (t < 0.16f) {
        float k = (0.16f - t) / 0.16f;
        return nariz + (1.0f - nariz) * sqrtf(fmaxf(0.0f, 1.0f - k * k));
    }
    if (t > 0.88f) {
        float k = (t - 0.88f) / 0.12f;
        return cauda + (1.0f - cauda) * sqrtf(fmaxf(0.0f, 1.0f - k * k));
    }
    if (t > 0.34f && t < 0.68f) /* cintura entre os paralamas */
        return 1.0f - 0.06f * sinf(PI * (t - 0.34f) / 0.34f);
    return 1.0f;
}

/* lataria em fatias, com faixas de sombra e brilho que imitam a curvatura */
static void lataria(const Visual *c, float comp, float meia, float nariz, float cauda, int tinta)
{
    static const float LAT[] = {-1.0f, -0.80f, -0.45f, 0.0f, 0.45f, 0.80f, 1.0f};
    static const float LUZ[] = {-0.45f, 0.38f, 0.02f, 0.18f, -0.04f, 0.10f, -0.62f};
    enum { FATIAS = 28 };
    for (int i = 0; i < FATIAS; i++) {
        float t0 = (float)i / FATIAS, t1 = (float)(i + 1) / FATIAS;
        float m0 = meia * perfil(t0, nariz, cauda), m1 = meia * perfil(t1, nariz, cauda);
        for (int j = 0; j < 6; j++) {
            Rgba a = tom(tinta, LUZ[j]), b = tom(tinta, LUZ[j + 1]);
            vertice_carro(c, t0 * comp, LAT[j] * m0, a);
            vertice_carro(c, t1 * comp, LAT[j] * m1, a);
            vertice_carro(c, t1 * comp, LAT[j + 1] * m1, b);
            vertice_carro(c, t0 * comp, LAT[j] * m0, a);
            vertice_carro(c, t1 * comp, LAT[j + 1] * m1, b);
            vertice_carro(c, t0 * comp, LAT[j + 1] * m0, b);
        }
    }
}

/* portas, macanetas, colunas, grade, placas e reflexos dos carros de passeio */
static void acabamento(const Visual *c, float L, float meia, int tinta)
{
    const Rgba fresta = cor(0x000000, 0.45f);
    for (int lado = -1; lado <= 1; lado += 2) {
        peca(c, L * 0.45f, lado * (meia - 2.6f), 0.9f, 4.0f, 0, fresta);
        peca(c, L * 0.64f, lado * (meia - 2.6f), 0.9f, 4.0f, 0, fresta);
        peca(c, L * 0.49f, lado * (meia - 2.0f), 3.2f, 1.3f, 0.6f, cor(0xe8ecf2, 0.9f));
        peca(c, L * 0.53f, lado * (meia - 5.0f), 2.0f, 2.4f, 0, tom(tinta, -0.45f));
        peca(c, L * 0.06f, lado * (meia * 0.34f), L * 0.18f, 0.8f, 0, cor(0xffffff, 0.35f));
    }
    peca(c, 0.8f, 0, 2.2f, meia * 0.85f, 1, cor(0x0e1013, 1));     /* grade        */
    peca(c, 0.4f, 0, 1.0f, 7, 0, cor(0xf1f3f5, 1));                /* placa frente */
    peca(c, L - 1.8f, 0, 1.4f, 8, 0, cor(0xf1f3f5, 1));            /* placa tras   */
    peca(c, L - 5.0f, 0, 0.8f, meia * 1.3f, 0, fresta);            /* porta-malas  */
    peca(c, L * 0.12f, -meia * 0.62f, L * 0.74f, 1.1f, 0.5f, cor(0xffffff, 0.28f));
    /* reflexo diagonal no para-brisa */
    vertice_carro(c, L * 0.29f, -meia * 0.45f, cor(0xffffff, 0.45f));
    vertice_carro(c, L * 0.39f, -meia * 0.05f, cor(0xffffff, 0.10f));
    vertice_carro(c, L * 0.39f, -meia * 0.40f, cor(0xffffff, 0.10f));
}

static void desenhar_carro(const Visual *c, ULONGLONG agora)
{
    static const int PINTURA[] = {0xc62828, 0x1e63c4, 0x14315f, 0x1f8a5b, 0x6a3fb0, 0xe8e9ec,
                                  0x22252b, 0x9aa1ab, 0xe36a1e, 0x0f8f9c, 0x7a1f2b, 0xb7c93a};
    int   m = c->modelo;
    float L = MODELOS[m].comp, meia = MODELOS[m].larg / 2;
    int   tinta = PINTURA[(embaralhar(c->id) >> 5) % 12];
    if (m == TAXI) tinta = 0xf5c518;
    if (m == AMBULANCIA) tinta = 0xf2f3f5;
    if (m == POLICIA) tinta = 0x171a21;
    if (m == BOMBEIRO) tinta = 0xd0211c;
    float x, y;

    for (int lado = -1; lado <= 1; lado += 2) { /* luz dos farois no asfalto */
        ponto(c, -14, lado * (meia - 6), &x, &y);
        brilho(x, y, 17, cor(0xfff2b0, 0.22f));
    }
    casco(c, 0, L + 6, meia + 5, 10, 10, cor(0x000000, 0.45f), cor(0x000000, 0.05f)); /* sombra */

    const float eixos[3] = {L * 0.12f, L * 0.72f, L * 0.86f};
    for (int e = 0; e < (m == CAMINHAO || m == ONIBUS || m == BOMBEIRO ? 3 : 2); e++)
        for (int lado = -1; lado <= 1; lado += 2) {
            peca(c, eixos[e], lado * (meia - 0.5f), 10, 6, 2, cor(0x0b0c0e, 1));
            peca(c, eixos[e] + 3, lado * (meia + 1.5f), 4, 1.6f, 0.5f, cor(0xaab0b8, 1));
        }
    float retrovisor = m == CAMINHAO ? 11.0f : m == ONIBUS ? 4.0f : L * 0.30f;
    for (int lado = -1; lado <= 1; lado += 2)
        peca(c, retrovisor, lado * (meia + 2), 4, 5, 1.5f, tom(tinta, -0.35f));

    int   pesado = m == ONIBUS || m == CAMINHAO || m == BOMBEIRO;
    float nariz = pesado ? 0.90f : m == ESPORTIVO ? 0.58f : 0.72f;
    float cauda = pesado ? 0.94f : m == SEDAN || m == TAXI || m == ESPORTIVO ? 0.78f : 0.88f;
    lataria(c, L, meia, nariz, cauda, tinta);

    switch (m) {
    case SEDAN:
    case TAXI:
    case HATCH:
    case ESPORTIVO: {
        float v0 = m == ESPORTIVO ? 0.36f : 0.27f, t0 = v0 + 0.13f;
        float t1 = m == HATCH ? 0.80f : m == ESPORTIVO ? 0.66f : 0.67f, v1 = t1 + 0.11f;
        for (int lado = -1; lado <= 1; lado += 2) /* vincos do capo */
            peca(c, 4, lado * (meia * 0.45f), L * v0 - 6, 1.2f, 0.5f, cor(0xffffff, 0.30f));
        if (m == ESPORTIVO) /* faixas de corrida */
            for (int lado = -1; lado <= 1; lado += 2)
                peca(c, 2, lado * 3.5f, L - 4, 3, 1, cor(0xffffff, 0.85f));
        casco(c, L * v0 - 1, L * v1 + 1, meia - 3, 5, 5, tom(tinta, -0.30f), tom(tinta, -0.45f));
        vidro(c, L * v0, meia - 5, L * t0, meia - 6);
        teto(c, L * t0, L * t1, meia - 5, tinta);
        vidro(c, L * t1, meia - 6, L * v1, meia - 5);
        if (m == ESPORTIVO) /* aerofolio */
            peca(c, L - 6, 0, 4, meia * 2 + 2, 1.5f, cor(0x14161a, 1));
        if (m == TAXI) { /* luminoso e quadriculado, sem letras */
            peca(c, L * 0.50f, 0, 6, 12, 2, cor(0xfdfdf5, 1));
            for (int i = 0; i < 10; i++)
                for (int lado = -1; lado <= 1; lado += 2)
                    peca(c, 8 + i * 3.4f, lado * (meia - 2) + (i % 2 ? 0.9f : -0.9f), 3.4f, 2, 0,
                         cor(0x16181c, 1));
        }
        break;
    }
    case SUV:
        casco(c, L * 0.26f, L * 0.95f, meia - 2, 5, 4, tom(tinta, -0.30f), tom(tinta, -0.45f));
        vidro(c, L * 0.27f, meia - 4, L * 0.40f, meia - 5);
        teto(c, L * 0.40f, L * 0.86f, meia - 4, tinta);
        vidro(c, L * 0.86f, meia - 5, L * 0.93f, meia - 4);
        for (int lado = -1; lado <= 1; lado += 2) /* bagageiro */
            peca(c, L * 0.43f, lado * (meia - 6), L * 0.40f, 2, 1, cor(0x1b1d21, 1));
        peca(c, L * 0.52f, 0, 8, 10, 2, cor(0x0f1a26, 0.85f)); /* teto solar */
        break;
    case PICAPE:
        vidro(c, L * 0.24f, meia - 4, L * 0.35f, meia - 5);
        teto(c, L * 0.35f, L * 0.52f, meia - 4, tinta);
        vidro(c, L * 0.52f, meia - 5, L * 0.56f, meia - 4);
        peca(c, L * 0.59f, 0, L * 0.37f, meia * 2 - 5, 2, cor(0x25272b, 1)); /* cacamba */
        for (int i = -2; i <= 2; i++)
            peca(c, L * 0.61f, i * 4.0f, L * 0.33f, 1, 0, cor(0x4a4d53, 1));
        break;
    case CAMINHAO:
        vidro(c, 6, meia - 3, 12, meia - 4);
        teto(c, 12, 20, meia - 3, tinta);
        peca(c, 21, 0, 3, meia * 2 - 8, 1, cor(0x111214, 1)); /* engate */
        casco(c, 24, L, meia + 1, 2, 2, cor(0xf6f7f8, 1), cor(0xaeb4bd, 1)); /* bau */
        for (float u = 31; u < L - 3; u += 8)
            peca(c, u, 0, 1.2f, meia * 2 - 2, 0, cor(0x8d939c, 0.8f));
        break;
    case ONIBUS:
        vidro(c, 3, meia - 3, 10, meia - 3);
        teto(c, 12, L - 5, meia - 4, tinta);
        for (float u = 13; u < L - 10; u += 9)
            for (int lado = -1; lado <= 1; lado += 2)
                peca(c, u, lado * (meia - 2.2f), 7, 2.6f, 1, cor(0x1c2f42, 1));
        peca(c, L * 0.24f, 0, 14, 12, 3, cor(0xdfe2e6, 1)); /* ar condicionado */
        peca(c, L * 0.62f, 0, 10, 10, 3, cor(0xdfe2e6, 1));
        vidro(c, L - 4, meia - 4, L - 1.5f, meia - 4);
        break;
    case POLICIA: /* viatura preta com portas e teto brancos */
        for (int lado = -1; lado <= 1; lado += 2)
            peca(c, L * 0.32f, lado * (meia - 2.5f), L * 0.34f, 4, 1.5f, cor(0xf4f5f7, 1));
        casco(c, L * 0.27f, L * 0.80f, meia - 3, 5, 5, tom(tinta, -0.30f), tom(tinta, -0.45f));
        vidro(c, L * 0.28f, meia - 5, L * 0.41f, meia - 6);
        teto(c, L * 0.41f, L * 0.67f, meia - 5, 0xf4f5f7);
        vidro(c, L * 0.67f, meia - 6, L * 0.78f, meia - 5);
        peca(c, 3, 0, 5, meia, 1.5f, cor(0xf4f5f7, 0.9f));
        break;
    case BOMBEIRO: /* cabine, faixa e escada */
        vidro(c, 6, meia - 3, 13, meia - 4);
        teto(c, 13, 24, meia - 3, tinta);
        casco(c, 27, L, meia, 2, 2, tom(tinta, 0.10f), tom(tinta, -0.35f));
        for (int lado = -1; lado <= 1; lado += 2) {
            peca(c, 28, lado * (meia - 2), L - 31, 2.2f, 1, cor(0xf5f5f0, 1)); /* faixa  */
            peca(c, 16, lado * 6.0f, L - 20, 2.4f, 1, cor(0xd9dde3, 1));       /* trilho */
        }
        for (float u = 19; u < L - 6; u += 7)
            peca(c, u, 0, 2, 12, 0, cor(0xc3c8d0, 1)); /* degraus */
        peca(c, L - 12, 0, 9, 9, 3, cor(0x9aa0a8, 1));
        break;
    default: /* ambulancia: cruz e faixas */
        vidro(c, L * 0.18f, meia - 3, L * 0.29f, meia - 4);
        casco(c, L * 0.34f, L - 2, meia - 2, 3, 3, cor(0xffffff, 1), cor(0xd7dbe0, 1));
        for (int lado = -1; lado <= 1; lado += 2)
            peca(c, 4, lado * (meia - 2), L - 8, 2.5f, 1, cor(0xd62d2d, 1));
        peca(c, L * 0.54f, 0, 16, 5, 1, cor(0xd62d2d, 1));
        peca(c, L * 0.54f + 5.5f, 0, 5, 16, 1, cor(0xd62d2d, 1));
        break;
    }

    if (!pesado && m != AMBULANCIA) acabamento(c, L, meia, tinta);

    for (int lado = -1; lado <= 1; lado += 2) { /* farois e lanternas */
        float w = lado * (meia - 6);
        peca(c, 0.5f, w, 3, 6, 1.4f, cor(0xfff7cf, 1));
        peca(c, L - 3, w, 2.6f, 6, 1.2f, cor(c->parado ? 0xff3b30 : 0x8d1f1a, 1));
        if (c->parado) {
            ponto(c, L + 1, w, &x, &y);
            brilho(x, y, 8, cor(0xff3b30, 0.55f));
        }
    }
    if (m == AMBULANCIA || m == POLICIA || m == BOMBEIRO) { /* giroflex alternado */
        int   vez = (agora / 150) % 2;
        int   esq = m == BOMBEIRO ? 0xff3b30 : 0x2d7dff; /* bombeiro: vermelho e ambar */
        int   dir = m == BOMBEIRO ? 0xffb000 : 0xff3b30;
        float u = m == POLICIA ? L * 0.50f : m == BOMBEIRO ? 9.0f : L * 0.30f;
        peca(c, u, -6, 5, 10, 1.5f, tom(esq, vez ? 0.0f : -0.65f));
        peca(c, u, 6, 5, 10, 1.5f, tom(dir, vez ? -0.65f : 0.0f));
        ponto(c, u + 2, vez ? -7.0f : 7.0f, &x, &y);
        brilho(x, y, 40, cor(vez ? esq : dir, 0.60f));
    }
}

static Visual *procurar(int id)
{
    for (int i = 0; i < MAX_VIS; i++)
        if (g_vis[i].usado && g_vis[i].id == id) return &g_vis[i];
    return NULL;
}

static Visual *novo(const CarroInfo *c)
{
    for (int i = 0; i < MAX_VIS; i++) {
        if (g_vis[i].usado) continue;
        Visual v = {.id = c->id, .via = c->via, .modelo = modelo_de(c->id, c->tipo),
                    .usado = 1, .s = 420.0f,
                    .lado = c->tipo == CARRO_NORMAL ? FAIXA : CORREDOR};
        g_vis[i] = v;
        return &g_vis[i];
    }
    return NULL;
}

static int de_emergencia(const Visual *v) { return v->modelo >= AMBULANCIA; }

static float velocidade(const Visual *v) { return de_emergencia(v) ? VELOC * 1.4f : VELOC; }

/* aproxima do alvo sem nunca andar de re */
static void mover(Visual *v, float alvo, float dt)
{
    float antes = v->s, passo = velocidade(v) * dt;
    if (alvo < v->s) v->s = v->s - alvo > passo ? v->s - passo : alvo;
    v->parado = antes - v->s < 0.2f;
}

static int na_fila_antes(const CarroInfo *a, const CarroInfo *b)
{
    int du = carro_urgencia(a->tipo) - carro_urgencia(b->tipo);
    if (du) return du > 0;
    int ea = a->estado == CARRO_AGUARDANDO, eb = b->estado == CARRO_AGUARDANDO;
    if (ea != eb) return ea;
    if (ea) return a->senha < b->senha;
    return a->progresso > b->progresso || (a->progresso == b->progresso && a->id < b->id);
}

/* traduz a foto da simulacao em posicoes na tela */
static void atualizar_carros(float dt)
{
    static CarroInfo lista[MAX_CARROS_LIM];
    int n = carros_listar(lista, MAX_CARROS_LIM);
    for (int i = 0; i < MAX_VIS; i++) g_vis[i].visto = 0;

    for (int i = 0; i < n; i++) {
        const CarroInfo *c = &lista[i];
        Visual          *v = procurar(c->id);
        if (!v) v = novo(c);
        if (!v) continue;
        v->visto = 1;
        if (c->estado == CARRO_ATRAVESSANDO) {
            v->saindo = 1;
            continue;
        }
        /* soma o tamanho dos veiculos a frente na mesma fileira: comuns e
         * emergencias andam lado a lado, em fileiras separadas */
        float alvo = PARADA;
        for (int j = 0; j < n; j++)
            if (j != i && lista[j].via == c->via && lista[j].estado != CARRO_ATRAVESSANDO &&
                (lista[j].tipo == CARRO_NORMAL) == (c->tipo == CARRO_NORMAL) &&
                na_fila_antes(&lista[j], c))
                alvo += MODELOS[modelo_de(lista[j].id, lista[j].tipo)].comp + FOLGA;
        if (c->estado == CARRO_APROXIMANDO)
            alvo = fmaxf(alvo, 420.0f + (PARADA - 420.0f) * c->progresso);
        mover(v, alvo, dt);
    }

    int passagem[MAX_VIAS] = {0}; /* via com emergencia chegando */
    for (int i = 0; i < MAX_VIS; i++)
        if (g_vis[i].usado && de_emergencia(&g_vis[i]) && g_vis[i].s > -60.0f)
            passagem[g_vis[i].via] = 1;

    for (int i = 0; i < MAX_VIS; i++) {
        Visual *v = &g_vis[i];
        if (!v->usado) continue;
        if (!v->visto) v->saindo = 1; /* thread terminou: sai da tela */
        if (!de_emergencia(v) && !v->saindo) { /* encosta para dar passagem */
            float alvo = passagem[v->via] ? ENCOSTADO : FAIXA, passo = 80.0f * dt;
            v->lado += fmaxf(-passo, fminf(passo, alvo - v->lado));
        }
        if (v->saindo) {
            v->s -= velocidade(v) * dt;
            v->parado = 0;
            if (v->s < -560.0f) v->usado = 0;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Semaforos e pedestres                                               */
/* ------------------------------------------------------------------ */
static void desenhar_semaforo(int via, Cor atual, int falha, ULONGLONG agora)
{
    /* ao lado da linha de retencao, fora das esquinas onde os pedestres esperam */
    static const float POS[MAX_VIAS][2] = {{-138, 114}, {-100, -142}, {138, -114}, {100, 142}};
    float x = MEIO + POS[via][0], y = MEIO + POS[via][1];
    brilho(x + 9, y + 11, 30, cor(0x000000, 0.5f));
    arredondado(x - 11, y - 29, 22, 58, 6, cor(0x15171a, 1));

    static const int ACESA[] = {0xff3b30, 0xffcc00, 0x30e060};
    static const int APAGADA[] = {0x4a1d1b, 0x4a3f14, 0x153d21};
    for (int k = 0; k < 3; k++) {
        float ly = y - 17 + k * 17;
        int   on = (int)atual == k;
        bola(x, ly, 7, cor(on ? ACESA[k] : APAGADA[k], 1));
        if (on) {
            brilho(x, ly, 24, cor(ACESA[k], 0.65f));
            bola(x - 2, ly - 2, 2, cor(0xffffff, 0.75f));
        }
    }
    if (falha && (agora / 350) % 2) { /* sensor em falha: alerta piscando */
        brilho(x, y - 40, 20, cor(0xff8a00, 0.9f));
        bola(x, y - 40, 6, cor(0xff8a00, 1));
    }
}

/*
 * Cada pedestre percorre: calcada ate o meio-fio (CHEGADA) -> espera o SIGA ->
 * faixa (TRAVESSIA) -> calcada ate sair da cena. 'd' e a distancia andada.
 */
#define MAX_PESSOAS 40
#define CHEGADA     286.0f
#define TRAVESSIA   188.0f

typedef struct {
    int   usado, vertical, camisa, cabelo, andando;
    int   calca, pele, mochila; /* mochila: cor, ou 0 se nao usa */
    float porte;                /* adultos e criancas            */
    float lado, sentido; /* qual faixa e de que ponta sai */
    float recuo;         /* para nao ficarem empilhados no meio-fio */
    float d, passo;      /* passo: fase da animacao das pernas */
} Pessoa;

static Pessoa g_pessoas[MAX_PESSOAS];

static void chegar_pedestres(void)
{
    static const int CAMISA[] = {0xe0556a, 0x3fa7d6, 0xf6d04d, 0x7bc96f, 0xb07ad9, 0xf08a3c, 0xf2f2f2};
    static const int CABELO[] = {0x2a1a10, 0x6b4a2a, 0xd9b36c, 0x151515, 0x9a9a9a};
    int quantos = (int)acaso(4, 9);
    for (int i = 0; i < MAX_PESSOAS && quantos > 0; i++) {
        if (g_pessoas[i].usado) continue;
        Pessoa p = {.usado = 1};
        p.vertical = acaso(0, 1) < 0.5f;
        p.lado = acaso(0, 1) < 0.5f ? -102.0f : 102.0f;
        p.sentido = acaso(0, 1) < 0.5f ? -1.0f : 1.0f;
        p.recuo = acaso(-9, 9);
        p.d = -acaso(0, 50);
        p.camisa = CAMISA[(int)acaso(0, 6.99f)];
        p.cabelo = CABELO[(int)acaso(0, 4.99f)];
        static const int CALCA[] = {0x2b3a55, 0x23262e, 0x6b5b45, 0x4a5568};
        static const int PELE[] = {0xf1c7a3, 0xd9a47c, 0xb07a52, 0x7a4e32};
        static const int MOCHILA[] = {0, 0, 0x8c2f39, 0x2f5d50, 0x33415c};
        p.calca = CALCA[(int)acaso(0, 3.99f)];
        p.pele = PELE[(int)acaso(0, 3.99f)];
        p.mochila = MOCHILA[(int)acaso(0, 4.99f)];
        p.porte = acaso(0, 1) < 0.18f ? 0.85f : acaso(1.10f, 1.28f);
        g_pessoas[i] = p;
        quantos--;
    }
}

/* posicao relativa ao centro e direcao do movimento */
static void trajeto(const Pessoa *p, float *x, float *y, float *dx, float *dy)
{
    float longe = p->sentido * (96.0f + fabsf(p->recuo) * 0.6f);
    float faixa = p->lado + p->recuo * 0.8f;
    float a, b, da = 0, db = 0; /* a: ao longo da faixa; b: transversal */

    if (p->d < CHEGADA) {
        a = longe;
        b = faixa + (p->lado > 0 ? 1.0f : -1.0f) * (CHEGADA - p->d);
        db = p->lado > 0 ? -1.0f : 1.0f;
    } else if (p->d < CHEGADA + TRAVESSIA) {
        float t = (p->d - CHEGADA) / TRAVESSIA;
        a = longe * (1.0f - 2.0f * t);
        b = faixa;
        da = -p->sentido;
    } else {
        a = -longe;
        b = faixa + (p->lado > 0 ? 1.0f : -1.0f) * (p->d - CHEGADA - TRAVESSIA);
        db = p->lado > 0 ? 1.0f : -1.0f;
    }
    *x = p->vertical ? b : a;
    *y = p->vertical ? a : b;
    *dx = p->vertical ? db : da;
    *dy = p->vertical ? da : db;
}

/* referencial do pedestre: 'f' para a frente, 'l' para o lado */
typedef struct { float x, y, dx, dy, k; } Corpo;

static void no_corpo(const Corpo *p, float f, float l, float *x, float *y)
{
    *x = p->x + (p->dx * f - p->dy * l) * p->k;
    *y = p->y + (p->dy * f + p->dx * l) * p->k;
}

/* elipse alinhada ao corpo, mais clara no centro */
static void elipse(const Corpo *p, float f, float l, float rf, float rl, Rgba centro, Rgba borda)
{
    float cx, cy, ax, ay, bx, by;
    no_corpo(p, f, l, &cx, &cy);
    for (int i = 0; i < 16; i++) {
        float a = i * PI / 8.0f, b = (i + 1) * PI / 8.0f;
        no_corpo(p, f + cosf(a) * rf, l + sinf(a) * rl, &ax, &ay);
        no_corpo(p, f + cosf(b) * rf, l + sinf(b) * rl, &bx, &by);
        vertice(cx, cy, centro);
        vertice(ax, ay, borda);
        vertice(bx, by, borda);
    }
}

/* braco ou perna: segmento grosso de pontas redondas */
static void membro(const Corpo *p, float f0, float l0, float f1, float l1, float r, Rgba c)
{
    float x0, y0, x1, y1;
    no_corpo(p, f0, l0, &x0, &y0);
    no_corpo(p, f1, l1, &x1, &y1);
    float vx = x1 - x0, vy = y1 - y0, n = sqrtf(vx * vx + vy * vy), raio = r * p->k;
    if (n > 0.01f) {
        float ox = -vy / n * raio, oy = vx / n * raio;
        float px[4] = {x0 + ox, x1 + ox, x1 - ox, x0 - ox};
        float py[4] = {y0 + oy, y1 + oy, y1 - oy, y0 - oy};
        quad(px, py, c);
    }
    bola(x0, y0, raio, c);
    bola(x1, y1, raio, c);
}

/* vista de cima: sapatos, pernas, bracos, tronco, mochila, cabeca e cabelo */
static void desenhar_pessoa(const Pessoa *p)
{
    float x, y, dx, dy;
    trajeto(p, &x, &y, &dx, &dy);
    Corpo corpo = {x + MEIO, y + MEIO, dx, dy, p->porte};
    float passo = p->andando ? sinf(p->passo) : 0.0f;
    const Rgba pele = cor(p->pele, 1), sapato = cor(0x15161a, 1);

    brilho(corpo.x + 5, corpo.y + 6, 13 * p->porte, cor(0x000000, 0.55f));
    for (int l = -1; l <= 1; l += 2) {
        float pe = passo * l * 7.0f;
        membro(&corpo, 0, l * 3.0f, pe, l * 3.2f, 2.5f, cor(p->calca, 1));
        elipse(&corpo, pe + 2.0f, l * 3.2f, 3.4f, 2.3f, sapato, sapato);
    }
    for (int l = -1; l <= 1; l += 2) {
        float mao = -passo * l * 5.5f + 1.0f;
        membro(&corpo, 0, l * 8.2f, mao * 0.6f, l * 9.4f, 2.3f, tom(p->camisa, -0.22f));
        membro(&corpo, mao * 0.6f, l * 9.4f, mao, l * 9.0f, 1.7f, pele);
    }
    elipse(&corpo, 0, 0, 5.2f, 9.4f, tom(p->camisa, 0.28f), tom(p->camisa, -0.30f));
    if (p->mochila)
        elipse(&corpo, -5.2f, 0, 3.6f, 5.6f, tom(p->mochila, 0.20f), tom(p->mochila, -0.35f));
    elipse(&corpo, 1.2f, -4.9f, 1.4f, 1.2f, pele, pele); /* orelhas */
    elipse(&corpo, 1.2f, 4.9f, 1.4f, 1.2f, pele, pele);
    elipse(&corpo, 6.0f, 0, 1.5f, 1.2f, pele, pele);     /* nariz   */
    elipse(&corpo, 1.4f, 0, 5.0f, 4.8f, tom(p->pele, 0.15f), pele);
    elipse(&corpo, 0.2f, 0, 4.6f, 4.9f, tom(p->cabelo, 0.25f), tom(p->cabelo, -0.20f));
}

/* desde_verde_ms < 0: sinal de pedestre fechado */
static void atualizar_pedestres(float dt, float desde_verde_ms, int duracao_ms)
{
    float vel_faixa = TRAVESSIA / (duracao_ms * 0.0007f);
    int   pode_sair = desde_verde_ms >= 0 && desde_verde_ms < duracao_ms * 0.25f;

    for (int i = 0; i < MAX_PESSOAS; i++) {
        Pessoa *p = &g_pessoas[i];
        if (!p->usado) continue;
        float antes = p->d;
        if (p->d < CHEGADA) {
            p->d = fminf(p->d + 190.0f * dt, CHEGADA);
        } else if (p->d == CHEGADA) { /* no meio-fio: so sai com tempo de sobra */
            if (pode_sair) p->d += vel_faixa * dt;
        } else if (p->d < CHEGADA + TRAVESSIA) {
            p->d += vel_faixa * dt; /* quem comecou sempre termina */
        } else {
            p->d += 80.0f * dt;
        }
        p->andando = p->d > antes;
        if (p->andando) p->passo += (p->d - antes) * 0.22f;
        if (p->d > 2 * CHEGADA + TRAVESSIA) p->usado = 0;
        else desenhar_pessoa(p);
    }
}

/* ------------------------------------------------------------------ */
/* Quadro: so le o estado da simulacao                                 */
/* ------------------------------------------------------------------ */
/* ------------------------------------------------------------------ */
/* Painel de estatisticas                                              */
/* ------------------------------------------------------------------ */
#define AMOSTRAS 60 /* uma por segundo */

static int       g_historico[AMOSTRAS];
static ULONGLONG g_inicio, g_proxima_amostra;

static void texto(float x, float y, float escala, Rgba tinta, const char *s)
{
    for (; *s; s++, x += 6 * escala) {
        for (size_t i = 0; i < sizeof FONTE / sizeof FONTE[0]; i++) {
            if (FONTE[i].c != *s) continue;
            for (int l = 0; l < 7; l++)
                for (int col = 0; col < 5; col++)
                    if (FONTE[i].linha[l] & (16 >> col))
                        retangulo(x + col * escala, y + l * escala, escala, escala, tinta);
            break;
        }
    }
}

/* rotulo a esquerda e valor alinhado a direita */
static void linha(float *y, const char *rotulo, const char *valor, Rgba tinta)
{
    texto(LADO + 16, *y, 2, cor(0xaab4c3, 1), rotulo);
    texto(LARGURA - 16 - 12.0f * strlen(valor), *y, 2, tinta, valor);
    *y += 21;
}

static void numero(float *y, const char *rotulo, int n)
{
    char s[16];
    snprintf(s, sizeof s, "%d", n);
    linha(y, rotulo, s, cor(0xffffff, 1));
}

static void titulo(float *y, const char *nome)
{
    *y += 7;
    texto(LADO + 16, *y, 2, cor(0x5cc8ff, 1), nome);
    retangulo(LADO + 16, *y + 17, PAINEL - 32, 1, cor(0x5cc8ff, 0.45f));
    *y += 25;
}

static void desenhar_painel(const EstadoCruzamento *e, ULONGLONG agora)
{
    static const char *const VIA[MAX_VIAS] = {"OESTE", "NORTE", "LESTE", "SUL"};
    static const int         SINAL[] = {0xff3b30, 0xffcc00, 0x30e060};
    static CarroInfo         lista[MAX_CARROS_LIM];
    CarrosStats              c;
    ControladorStats         k;
    carros_estatisticas(&c);
    controlador_estatisticas(&k);
    int n = carros_listar(lista, MAX_CARROS_LIM);

    int esperando[MAX_VIAS] = {0}, total = 0, falhas = 0;
    const CarroInfo *urgente = NULL;
    for (int i = 0; i < n; i++) {
        if (lista[i].estado == CARRO_AGUARDANDO) esperando[lista[i].via]++, total++;
        if (lista[i].tipo != CARRO_NORMAL && lista[i].estado != CARRO_ATRAVESSANDO &&
            (!urgente || carro_urgencia(lista[i].tipo) > carro_urgencia(urgente->tipo)))
            urgente = &lista[i];
    }
    if (agora >= g_proxima_amostra) {
        memmove(g_historico, g_historico + 1, (AMOSTRAS - 1) * sizeof g_historico[0]);
        g_historico[AMOSTRAS - 1] = total;
        g_proxima_amostra = agora + 1000;
    }

    retangulo(LADO, 0, PAINEL, LADO, cor(0x141922, 1)); /* cobre o que saiu da cena */
    retangulo(LADO, 0, 3, LADO, cor(0x5cc8ff, 1));

    char     s[32];
    unsigned seg = (unsigned)((agora - g_inicio) / 1000);
    float    y = 12;
    texto(LADO + 16, y, 3, cor(0xffffff, 1), "ESTATISTICAS");
    y += 28;
    snprintf(s, sizeof s, "%02u:%02u", seg / 60, seg % 60);
    linha(&y, "TEMPO", s, cor(0xffffff, 1));

    titulo(&y, "VEICULOS");
    snprintf(s, sizeof s, "%d/%d", c.ativos, carros_max());
    linha(&y, "NA PISTA", s, cor(0xffffff, 1));
    numero(&y, "CRIADOS", c.criados);
    numero(&y, "ATRAVESSARAM", c.finalizados);
    numero(&y, "POR MINUTO", seg ? (int)(c.finalizados * 60u / seg) : 0);
    numero(&y, "NEGADOS: LIMITE", c.negados_limite);

    titulo(&y, "FILA POR VIA");
    for (int v = 0; v < e->num_vias; v++) {
        bola(LADO + 22, y + 7, 6, cor(SINAL[e->cor[v]], 1));
        texto(LADO + 36, y, 2, cor(0xaab4c3, 1), VIA[v]);
        float barra = esperando[v] > 12 ? 12.0f : (float)esperando[v];
        retangulo(LADO + 112, y + 2, 144, 10, cor(0x2a3240, 1));
        retangulo(LADO + 112, y + 2, barra * 12.0f, 10, cor(e->falha[v] ? 0xff8a00 : 0x5cc8ff, 1));
        snprintf(s, sizeof s, "%d", esperando[v]);
        texto(LARGURA - 16 - 12.0f * strlen(s), y, 2, cor(0xffffff, 1), s);
        y += 21;
    }

    titulo(&y, "CONTROLADOR");
    linha(&y, "PEDESTRE",
          e->pedestre_verde ? "SIGA" : e->pedestre_pedido ? "AGUARDA" : "PARE",
          cor(e->pedestre_verde ? 0x30e060 : e->pedestre_pedido ? 0xffcc00 : 0xff6b60, 1));
    numero(&y, "TRAVESSIAS", k.pedestres);
    numero(&y, "TROCAS DE VERDE", k.trocas);
    numero(&y, "EVENTOS TRATADOS", k.eventos);
    numero(&y, "EVENTOS NA FILA", fila_eventos_tamanho());
    numero(&y, "DESCARTADOS", sensor_descartados());

    titulo(&y, "EMERGENCIAS");
    numero(&y, "REGISTRADAS", k.emergencias);
    if (urgente) {
        const char *nome = urgente->tipo == CARRO_BOMBEIRO    ? "BOMBEIRO"
                           : urgente->tipo == CARRO_AMBULANCIA ? "AMBULANCIA"
                                                               : "POLICIA";
        linha(&y, nome, VIA[urgente->via], cor((agora / 300) % 2 ? 0xff3b30 : 0x5c9dff, 1));
    } else {
        linha(&y, "EM CURSO", "NENHUMA", cor(0x7f8a99, 1));
    }
    for (int v = 0; v < e->num_vias; v++) falhas += e->falha[v];
    snprintf(s, sizeof s, "%d", falhas);
    linha(&y, "SENSOR EM FALHA", s, cor(falhas ? 0xff8a00 : 0xffffff, 1));

    titulo(&y, "ESPERANDO - 60 S");
    int maior = 4; /* escala minima do grafico */
    for (int i = 0; i < AMOSTRAS; i++)
        if (g_historico[i] > maior) maior = g_historico[i];
    float base = LADO - 12.0f, altura = base - y - 4.0f;
    retangulo(LADO + 16, y, PAINEL - 32, base - y, cor(0x1d2430, 1));
    for (int i = 0; i < AMOSTRAS; i++) {
        float h = altura * g_historico[i] / maior;
        retangulo(LADO + 16 + i * 4.8f, base - h, 3.8f, h, cor(0x5cc8ff, 0.9f));
    }
    snprintf(s, sizeof s, "MAX %d", maior);
    texto(LADO + 20, y + 4, 1, cor(0xaab4c3, 1), s);
}

static void montar_quadro(ULONGLONG *verde_desde, float dt, int duracao_pedestre_ms)
{
    EstadoCruzamento e;
    estado_copiar(&e);
    ULONGLONG agora = GetTickCount64();

    g_nv = g_nfundo; /* reaproveita o cenario */
    atualizar_carros(dt);

    if (!e.pedestre_verde) *verde_desde = 0;
    else if (!*verde_desde) *verde_desde = agora;

    static int pedido_antes;
    if (e.pedestre_pedido && !pedido_antes) chegar_pedestres(); /* apertaram o botao */
    pedido_antes = e.pedestre_pedido;

    for (int i = 0; i < MAX_VIS; i++)
        if (g_vis[i].usado) desenhar_carro(&g_vis[i], agora);
    atualizar_pedestres(dt, *verde_desde ? (float)(agora - *verde_desde) : -1.0f,
                        duracao_pedestre_ms);
    for (int v = 0; v < e.num_vias; v++) desenhar_semaforo(v, e.cor[v], e.falha[v], agora);
    desenhar_painel(&e, agora); /* por ultimo: fica sobre a borda da cena */
}

#ifdef _WIN32
/* ------------------------------------------------------------------ */
/* Placa de video                                                      */
/* ------------------------------------------------------------------ */
static void liberar(void *p)
{
    if (p) IUnknown_Release((IUnknown *)p);
}

static void video_encerrar(void)
{
    liberar(g_raster);
    liberar(g_mistura);
    liberar(g_vb);
    liberar(g_layout);
    liberar(g_ps);
    liberar(g_vs);
    liberar(g_alvo);
    liberar(g_swap);
    liberar(g_ctx);
    liberar(g_dev);
}

static int compilar(const char *entrada, const char *perfil, ID3DBlob **codigo)
{
    ID3DBlob *erros = NULL;
    HRESULT   hr = D3DCompile(HLSL, sizeof HLSL - 1, NULL, NULL, NULL, entrada, perfil, 0, 0,
                              codigo, &erros);
    if (FAILED(hr) && erros)
        logger_registrar("ERRO", "grafico: %s", (const char *)ID3D10Blob_GetBufferPointer(erros));
    liberar(erros);
    return SUCCEEDED(hr) ? 0 : -1;
}

static HRESULT criar_dispositivo(HWND janela, D3D_DRIVER_TYPE tipo, UINT amostras)
{
    DXGI_SWAP_CHAIN_DESC sd;
    memset(&sd, 0, sizeof sd);
    sd.BufferCount = 1;
    sd.BufferDesc.Width = LARGURA;
    sd.BufferDesc.Height = LADO;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = janela;
    sd.SampleDesc.Count = amostras; /* antisserrilhado */
    sd.Windowed = TRUE;
    return D3D11CreateDeviceAndSwapChain(NULL, tipo, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &sd,
                                         &g_swap, &g_dev, NULL, &g_ctx);
}

static int video_iniciar(HWND janela)
{
    HRESULT hr = criar_dispositivo(janela, D3D_DRIVER_TYPE_HARDWARE, 4);
    if (FAILED(hr)) hr = criar_dispositivo(janela, D3D_DRIVER_TYPE_HARDWARE, 1);
    if (FAILED(hr)) hr = criar_dispositivo(janela, D3D_DRIVER_TYPE_WARP, 1); /* software */
    if (FAILED(hr)) return -1;

    ID3D11Texture2D *fundo = NULL;
    if (FAILED(IDXGISwapChain_GetBuffer(g_swap, 0, &IID_ID3D11Texture2D, (void **)&fundo))) return -1;
    hr = ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)fundo, NULL, &g_alvo);
    liberar(fundo);
    if (FAILED(hr)) return -1;

    ID3DBlob *vs = NULL, *ps = NULL;
    int       ok = compilar("vs", "vs_4_0", &vs) == 0 && compilar("ps", "ps_4_0", &ps) == 0;
    const D3D11_INPUT_ELEMENT_DESC campos[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    ok = ok &&
         SUCCEEDED(ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(vs),
                                                   ID3D10Blob_GetBufferSize(vs), NULL, &g_vs)) &&
         SUCCEEDED(ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(ps),
                                                  ID3D10Blob_GetBufferSize(ps), NULL, &g_ps)) &&
         SUCCEEDED(ID3D11Device_CreateInputLayout(g_dev, campos, 2, ID3D10Blob_GetBufferPointer(vs),
                                                  ID3D10Blob_GetBufferSize(vs), &g_layout));
    liberar(vs);
    liberar(ps);
    if (!ok) return -1;

    D3D11_BLEND_DESC mistura; /* transparencia para sombras e brilhos */
    memset(&mistura, 0, sizeof mistura);
    mistura.RenderTarget[0].BlendEnable = TRUE;
    mistura.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    mistura.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    mistura.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    mistura.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    mistura.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    mistura.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    mistura.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(ID3D11Device_CreateBlendState(g_dev, &mistura, &g_mistura))) return -1;

    /* sem descarte de faces: o referencial dos carros espelha os triangulos */
    D3D11_RASTERIZER_DESC raster;
    memset(&raster, 0, sizeof raster);
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    raster.MultisampleEnable = TRUE;
    if (FAILED(ID3D11Device_CreateRasterizerState(g_dev, &raster, &g_raster))) return -1;

    D3D11_BUFFER_DESC bd;
    memset(&bd, 0, sizeof bd);
    bd.ByteWidth = sizeof g_v;
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return SUCCEEDED(ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_vb)) ? 0 : -1;
}

/* a janela mudou de tamanho: refaz os buffers com o tamanho novo */
static void redimensionar(UINT largura, UINT altura)
{
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
    liberar(g_alvo);
    g_alvo = NULL;
    if (FAILED(IDXGISwapChain_ResizeBuffers(g_swap, 0, largura, altura, DXGI_FORMAT_UNKNOWN, 0)))
        return;
    ID3D11Texture2D *fundo = NULL;
    if (FAILED(IDXGISwapChain_GetBuffer(g_swap, 0, &IID_ID3D11Texture2D, (void **)&fundo))) return;
    ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)fundo, NULL, &g_alvo);
    liberar(fundo);
}

static HRESULT apresentar(HWND janela)
{
    static UINT larg_atual = LARGURA, alt_atual = LADO;
    RECT        cliente;
    if (GetClientRect(janela, &cliente) && cliente.right > 0 && cliente.bottom > 0 &&
        ((UINT)cliente.right != larg_atual || (UINT)cliente.bottom != alt_atual)) {
        larg_atual = (UINT)cliente.right;
        alt_atual = (UINT)cliente.bottom;
        redimensionar(larg_atual, alt_atual);
    }
    if (!g_alvo) return E_FAIL;

    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)g_vb, 0, D3D11_MAP_WRITE_DISCARD,
                                          0, &m))) {
        memcpy(m.pData, g_v, g_nv * sizeof g_v[0]);
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)g_vb, 0);
    }
    /* maior area com a proporcao da cena, centralizada; a sobra fica preta */
    float escala = fminf((float)larg_atual / LARGURA, (float)alt_atual / LADO);
    float w = LARGURA * escala, h = LADO * escala;
    D3D11_VIEWPORT area = {(larg_atual - w) / 2, (alt_atual - h) / 2, w, h, 0, 1};
    const float    preto[4] = {0, 0, 0, 1};
    UINT           passo = sizeof(Vertice), desloc = 0;

    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_alvo, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(g_ctx, g_alvo, preto);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, g_mistura, NULL, 0xffffffff);
    ID3D11DeviceContext_RSSetState(g_ctx, g_raster);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &area);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, g_layout);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &g_vb, &passo, &desloc);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps, NULL, 0);
    ID3D11DeviceContext_Draw(g_ctx, g_nv, 0);
    return IDXGISwapChain_Present(g_swap, 1, 0); /* vsync: sem espera ocupada */
}

/* ------------------------------------------------------------------ */
/* Janela                                                              */
/* ------------------------------------------------------------------ */
static LRESULT CALLBACK ao_receber(HWND j, UINT msg, WPARAM w, LPARAM l)
{
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(j, msg, w, l);
}

int grafico_executar(void)
{
    HINSTANCE inst = GetModuleHandleA(NULL);
    WNDCLASSA classe;
    memset(&classe, 0, sizeof classe);
    classe.lpfnWndProc = ao_receber;
    classe.hInstance = inst;
    classe.hCursor = LoadCursor(NULL, IDC_ARROW);
    classe.lpszClassName = "SemaforoGrafico";
    RegisterClassA(&classe);

    const DWORD estilo = WS_OVERLAPPEDWINDOW; /* minimizar, maximizar e redimensionar */
    RECT        r = {0, 0, LARGURA, LADO};
    AdjustWindowRect(&r, estilo, FALSE);
    HWND janela = CreateWindowA(classe.lpszClassName, "Semaforo Inteligente", estilo, CW_USEDEFAULT,
                                CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst,
                                NULL);
    if (!janela || video_iniciar(janela) != 0) {
        logger_registrar("ERRO", "grafico: nao foi possivel criar a janela ou o dispositivo");
        MessageBoxA(NULL, "Nao foi possivel iniciar a janela grafica.", "Semaforo", MB_ICONERROR);
        if (janela) DestroyWindow(janela);
        video_encerrar();
        return -1;
    }
    ShowWindow(janela, SW_SHOWNORMAL);
    logger_registrar("INFO", "janela grafica aberta");

    montar_fundo();
    g_inicio = GetTickCount64();
    int      pedestre_ms = sim_int_cfg("tempo_pedestre_ms", 3000, 100, 60000);
    ULONGLONG anterior = GetTickCount64(), verde_desde = 0;

    for (int aberta = 1; aberta;) {
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) aberta = 0;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (!aberta) break;

        ULONGLONG agora = GetTickCount64();
        float     dt = fminf((float)(agora - anterior) / 1000.0f, 0.1f);
        anterior = agora;
        montar_quadro(&verde_desde, dt, pedestre_ms);
        /* minimizada ou encoberta, Present volta na hora: evita girar a CPU */
        if (apresentar(janela) != S_OK || IsIconic(janela)) Sleep(30);
    }

    video_encerrar();
    UnregisterClassA(classe.lpszClassName, inst);
    logger_registrar("INFO", "janela grafica fechada");
    return 0;
}

#else /* Linux */

int grafico_executar(void)
{
    if (janela_abrir("Semaforo Inteligente", LARGURA, LADO) != 0) {
        logger_registrar("ERRO", "grafico: nao foi possivel criar a janela OpenGL");
        fprintf(stderr, "erro: nao foi possivel iniciar a janela grafica (DISPLAY e OpenGL)\n");
        return -1;
    }
    logger_registrar("INFO", "janela grafica aberta");

    montar_fundo();
    g_inicio = GetTickCount64();
    int       pedestre_ms = sim_int_cfg("tempo_pedestre_ms", 3000, 100, 60000);
    ULONGLONG anterior = GetTickCount64(), verde_desde = 0;

    while (janela_aberta() && !cli_interrompido()) {
        ULONGLONG agora = GetTickCount64();
        float     dt = fminf((float)(agora - anterior) / 1000.0f, 0.1f);
        anterior = agora;
        montar_quadro(&verde_desde, dt, pedestre_ms);
        janela_desenhar(&g_v[0].x, (int)g_nv);
        /* cerca de 60 quadros por segundo, mesmo sem vsync */
        ULONGLONG gasto = GetTickCount64() - agora;
        if (gasto < 16) {
            struct timespec pausa = {0, (long)(16 - gasto) * 1000000L};
            nanosleep(&pausa, NULL);
        }
    }

    janela_fechar();
    logger_registrar("INFO", "janela grafica fechada");
    return 0;
}
#endif
