/* controlador.c - consome a fila, decide fases, trata emergencia/pedestre */
#define _POSIX_C_SOURCE 200809L
#include <string.h>

#include "controlador.h"

#include "atuador.h"
#include "estado.h"
#include "fila_eventos.h"

typedef enum { FASE_VERDE, FASE_AMARELO, FASE_LIMPEZA, FASE_PEDESTRE } Fase;

#define MAX_EMERG 32

/* veiculo de emergencia que ainda nao saiu do cruzamento */
typedef struct { int id, via, urgencia; } Emergencia;

/* Tudo aqui pertence somente a thread do controlador (nao precisa de mutex) */
typedef struct {
    Fase            fase;
    int             via; /* via da fase atual/anterior */
    struct timespec inicio, prazo;
    struct timespec garantia, limite; /* verde de emergencia: minimo e teto */
    int             fila[MAX_VIAS];
    int             falha[MAX_VIAS];
    struct timespec ts_sensor[MAX_VIAS]; /* noticia de sensor mais nova */
    Emergencia      emerg[MAX_EMERG];    /* em ordem de chegada */
    int             n_emerg;
    int             pedestre_pendente;
} Ctl;

static ControladorCfg   g_cfg;
static Ctl              g_c;
static pthread_t        g_tid;
static int              g_rodando;
static ControladorStats g_st; /* lido pela CLI: protegido por g_stmu */
static pthread_mutex_t  g_stmu = PTHREAD_MUTEX_INITIALIZER;

static void contar(int *campo)
{
    pthread_mutex_lock(&g_stmu);
    (*campo)++;
    pthread_mutex_unlock(&g_stmu);
}

void controlador_cfg_de_config(ControladorCfg *c)
{
    c->verde_min_ms      = sim_int_cfg("tempo_verde_min_ms", 3000, 100, 60000);
    c->verde_max_ms      = sim_int_cfg("tempo_verde_max_ms", 8000, 100, 120000);
    c->amarelo_ms        = sim_int_cfg("tempo_amarelo_ms", 1000, 100, 10000);
    c->vermelho_total_ms = sim_int_cfg("tempo_vermelho_total_ms", 500, 0, 10000);
    c->pedestre_ms       = sim_int_cfg("tempo_pedestre_ms", 3000, 100, 60000);
    c->emergencia_ms     = sim_int_cfg("tempo_emergencia_ms", 3000, 100, 60000);
}

static void iniciar_fase(Fase f, int duracao_ms)
{
    g_c.fase = f;
    sim_agora(&g_c.inicio);
    g_c.prazo = sim_somar_ms(g_c.inicio, duracao_ms);
}

/* Remove a emergencia do carro 'id' ou, com id < 0, todas as da via */
static void remover_emergencia(int id, int via)
{
    int j = 0;
    for (int i = 0; i < g_c.n_emerg; i++)
        if (id >= 0 ? g_c.emerg[i].id != id : g_c.emerg[i].via != via) g_c.emerg[j++] = g_c.emerg[i];
    g_c.n_emerg = j;
}

/* Emergencia mais urgente (a mais antiga no empate); NULL se nao houver */
static const Emergencia *mais_urgente(void)
{
    const Emergencia *m = NULL;
    for (int i = 0; i < g_c.n_emerg; i++)
        if (!m || g_c.emerg[i].urgencia > m->urgencia) m = &g_c.emerg[i];
    return m;
}

static int urgencia_na_via(int via)
{
    int u = 0;
    for (int i = 0; i < g_c.n_emerg; i++)
        if (g_c.emerg[i].via == via && g_c.emerg[i].urgencia > u) u = g_c.emerg[i].urgencia;
    return u;
}

static void garantir_verde(void)
{
    struct timespec agora;
    sim_agora(&agora);
    g_c.garantia = sim_somar_ms(agora, g_cfg.emergencia_ms);
    g_c.limite = sim_somar_ms(agora, 4L * g_cfg.emergencia_ms);
}

/* sem sensor nao se sabe a fila: supoe que ha demanda (falha segura) */
static int tem_demanda(int v) { return g_c.falha[v] || g_c.fila[v] > 0; }

static int proxima_via(void)
{
    int nv = carros_num_vias();
    for (int i = 1; i <= nv; i++) {
        int v = (g_c.via + i) % nv;
        if (tem_demanda(v)) return v;
    }
    return g_c.via;
}

static void abrir_via(int via)
{
    g_c.via = via;
    iniciar_fase(FASE_VERDE, g_cfg.verde_min_ms);
    memset(&g_c.garantia, 0, sizeof g_c.garantia);
    memset(&g_c.limite, 0, sizeof g_c.limite);
    if (urgencia_na_via(via)) garantir_verde();
    if (atuador_mudar_via(via, COR_VERDE) == 0) contar(&g_st.trocas);
}

/* Decide se o verde atual continua. Chamada apos cada evento e no prazo. */
static void avaliar_verde(void)
{
    struct timespec agora;
    sim_agora(&agora);
    struct timespec t_min = sim_somar_ms(g_c.inicio, g_cfg.verde_min_ms);
    struct timespec t_max = sim_somar_ms(g_c.inicio, g_cfg.verde_max_ms);
    int garantido = sim_cmp(agora, g_c.garantia) < 0;
    /* teto vencido: o aviso de saida se perdeu, desiste de esperar */
    if (urgencia_na_via(g_c.via) && sim_cmp(agora, g_c.limite) >= 0) remover_emergencia(-1, g_c.via);
    int               aqui = urgencia_na_via(g_c.via);
    const Emergencia *m = mais_urgente();
    int               trocar = 0;

    if (aqui || garantido) {
        /* so interrompe para uma emergencia MAIS urgente em outra via */
        trocar = m && m->via != g_c.via && m->urgencia > aqui;
    } else if (m) {
        trocar = 1; /* emergencia em outra via ignora o verde minimo */
    } else if (sim_cmp(agora, t_min) >= 0) {
        int outra = 0;
        for (int v = 0; v < carros_num_vias(); v++)
            if (v != g_c.via && tem_demanda(v)) outra = 1;
        int atual_vazia = !tem_demanda(g_c.via);
        trocar = g_c.pedestre_pendente ||
                 (outra && (atual_vazia || sim_cmp(agora, t_max) >= 0));
    }

    if (trocar) {
        iniciar_fase(FASE_AMARELO, g_cfg.amarelo_ms);
        atuador_mudar_via(g_c.via, COR_AMARELO);
        return;
    }
    /* continua verde: proximo instante em que a decisao pode mudar */
    if (garantido) g_c.prazo = g_c.garantia;
    else if (aqui) g_c.prazo = g_c.limite;
    else if (sim_cmp(agora, t_min) < 0) g_c.prazo = t_min;
    else if (sim_cmp(agora, t_max) < 0) g_c.prazo = t_max;
    else g_c.prazo = sim_somar_ms(agora, g_cfg.verde_min_ms);
}

/* Prazo da fase venceu */
static void avancar_fase(void)
{
    switch (g_c.fase) {
    case FASE_VERDE:
        avaliar_verde();
        break;
    case FASE_AMARELO:
        atuador_mudar_via(g_c.via, COR_VERMELHO);
        iniciar_fase(FASE_LIMPEZA, g_cfg.vermelho_total_ms);
        break;
    case FASE_LIMPEZA:
        if (g_c.n_emerg > 0) {
            abrir_via(mais_urgente()->via);
        } else if (g_c.pedestre_pendente) {
            g_c.pedestre_pendente = 0;
            estado_definir_pedido(0);
            iniciar_fase(FASE_PEDESTRE, g_cfg.pedestre_ms);
            if (atuador_pedestre(1) == 0) contar(&g_st.pedestres);
        } else {
            abrir_via(proxima_via());
        }
        break;
    case FASE_PEDESTRE:
        /* a travessia nunca e interrompida, nem por emergencia */
        atuador_pedestre(0);
        iniciar_fase(FASE_LIMPEZA, g_cfg.vermelho_total_ms);
        break;
    }
}

/* A fila reordena por prioridade: descarta noticia de sensor ja superada */
static void atualizar_sensor(int via, int falha, struct timespec ts)
{
    if (sim_cmp(ts, g_c.ts_sensor[via]) < 0) return;
    g_c.ts_sensor[via] = ts;
    if (g_c.falha[via] != falha)
        logger_registrar(falha ? "WARN" : "INFO", "controlador: via %d %s", via,
                         falha ? "sem sensor, usando tempo fixo" : "com sensor novamente");
    g_c.falha[via] = falha;
    estado_definir_falha(via, falha);
}

static void registrar_emergencia(const EventoSim *ev)
{
    TipoCarro tipo = (TipoCarro)ev->valor;
    /* o mesmo veiculo e avisado pela sirene e, depois, na linha de retencao */
    for (int i = 0; i < g_c.n_emerg; i++)
        if (g_c.emerg[i].id == ev->carro_id) return;
    contar(&g_st.emergencias);
    logger_registrar("INFO", "controlador: EMERGENCIA (%s) na via %d", carro_tipo_str(tipo), ev->via);
    g_c.fila[ev->via]++;
    if (g_c.n_emerg < MAX_EMERG)
        g_c.emerg[g_c.n_emerg++] = (Emergencia){ev->carro_id, ev->via, carro_urgencia(tipo)};
    else
        logger_registrar("WARN", "controlador: emergencias demais; via %d segue no ciclo", ev->via);
    if (g_c.fase == FASE_VERDE && g_c.via == ev->via) garantir_verde(); /* ja aberta */
}

static void tratar_evento(const EventoSim *ev)
{
    contar(&g_st.eventos);
    if (ev->tipo == EV_PEDESTRE) {
        if (!g_c.pedestre_pendente && g_c.fase != FASE_PEDESTRE) {
            g_c.pedestre_pendente = 1;
            estado_definir_pedido(1);
            logger_registrar("INFO", "controlador: pedido de pedestre registrado");
        }
        return;
    }
    if (ev->tipo == EV_FIM_CENARIO) {
        logger_registrar("INFO", "controlador: fim do cenario");
        return;
    }
    int v = ev->via;
    if (v < 0 || v >= carros_num_vias()) {
        logger_registrar("ERRO", "controlador: evento %d com via invalida (%d)", (int)ev->tipo, v);
        return;
    }
    switch (ev->tipo) {
    case EV_CARRO_CHEGOU: g_c.fila[v]++; break;
    case EV_CARRO_SAIU:
        if (g_c.fila[v] > 0) g_c.fila[v]--;
        remover_emergencia(ev->carro_id, v); /* sem efeito para carro comum */
        break;
    case EV_LEITURA_FILA:
        atualizar_sensor(v, 0, ev->ts);
        g_c.fila[v] = ev->valor;
        break;
    case EV_EMERGENCIA: registrar_emergencia(ev); break;
    case EV_FALHA_SENSOR:
        /* carro_id != 0: falha pontual de uma deteccao, o sensor segue ativo */
        if (ev->carro_id == 0) atualizar_sensor(v, 1, ev->ts);
        break;
    case EV_SENSOR_RESTAURADO: atualizar_sensor(v, 0, ev->ts); break;
    case EV_PEDESTRE:
    case EV_FIM_CENARIO: break; /* tratados acima */
    }
    estado_definir_fila(v, g_c.fila[v]);
}

static void *controlador_thread(void *arg)
{
    (void)arg;
    abrir_via(0);
    for (;;) {
        EventoSim       ev;
        struct timespec agora;
        sim_agora(&agora);
        /* o prazo e conferido antes da fila para que um fluxo continuo de
         * eventos nao adie a troca de fase */
        if (sim_cmp(agora, g_c.prazo) >= 0) {
            avancar_fase();
            continue;
        }
        int r = fila_eventos_receber(&ev, &g_c.prazo);
        if (r == FILA_FECHADA) break;
        if (r == FILA_OK) {
            tratar_evento(&ev);
            if (g_c.fase == FASE_VERDE) avaliar_verde();
        }
    }
    atuador_tudo_vermelho();
    return NULL;
}

int controlador_iniciar(const ControladorCfg *cfg)
{
    if (g_rodando || !cfg || cfg->verde_min_ms < 1 || cfg->amarelo_ms < 1 ||
        cfg->vermelho_total_ms < 0 || cfg->pedestre_ms < 1 || cfg->emergencia_ms < 1)
        return -1;
    g_cfg = *cfg;
    if (g_cfg.verde_max_ms < g_cfg.verde_min_ms) {
        logger_registrar("WARN", "config: verde maximo menor que o minimo; usando o minimo");
        g_cfg.verde_max_ms = g_cfg.verde_min_ms;
    }
    /* quem entrou no cruzamento no fim do verde precisa de tempo para sair */
    CarrosCfg cc;
    carros_cfg_de_config(&cc);
    int minimo = cc.tempo_travessia_ms - g_cfg.amarelo_ms;
    if (g_cfg.vermelho_total_ms < minimo) {
        logger_registrar("WARN", "vermelho total ajustado para %d ms (tempo de travessia)", minimo);
        g_cfg.vermelho_total_ms = minimo;
    }
    memset(&g_c, 0, sizeof g_c);
    memset(&g_st, 0, sizeof g_st);
    if (pthread_create(&g_tid, NULL, controlador_thread, NULL) != 0) {
        logger_registrar("ERRO", "falha ao criar thread do controlador");
        return -1;
    }
    g_rodando = 1;
    logger_registrar("INFO", "controlador iniciado");
    return 0;
}

void controlador_parar(void)
{
    if (!g_rodando) return;
    fila_eventos_fechar();
    pthread_join(g_tid, NULL);
    g_rodando = 0;
    logger_registrar("INFO", "controlador encerrado");
}

void controlador_estatisticas(ControladorStats *out)
{
    pthread_mutex_lock(&g_stmu);
    *out = g_st;
    pthread_mutex_unlock(&g_stmu);
}
