/*
 * contrato_sim.h  (Membro 2 - Simulação)
 *
 * Tipos e funções COMPARTILHADAS entre o módulo de simulação (carro, gerador,
 * sensor, cenário) e os módulos dos outros membros (fila de eventos, logger,
 * config). É a "interface" entre as partes do grupo.
 *
 * ATENÇÃO: se os nomes reais em fila_eventos.h / logger.h / config.h forem
 * diferentes, ajuste APENAS este arquivo (adaptador). Os módulos da simulação
 * só usam as 3 funções declaradas na seção "Dependências".
 */
#ifndef CONTRATO_SIM_H
#define CONTRATO_SIM_H

#include <pthread.h>
#include <time.h>

/* ------------------------------------------------------------------ */
/* Evento produzido pela simulação e consumido pelo controlador        */
/* ------------------------------------------------------------------ */
typedef enum {
    EV_CARRO_CHEGOU = 1,   /* sensor detectou carro na linha de retenção   */
    EV_CARRO_SAIU,         /* carro terminou de atravessar o cruzamento    */
    EV_LEITURA_FILA,       /* leitura periódica/forçada: valor = tam. fila */
    EV_EMERGENCIA,         /* veículo de emergência detectado na via       */
    EV_FALHA_SENSOR,       /* sensor da via falhou (simulado)              */
    EV_SENSOR_RESTAURADO,  /* sensor voltou a funcionar                    */
    EV_FIM_CENARIO,        /* script de cenário terminou                   */
    EV_PEDESTRE            /* botão de pedestre (comando da CLI)           */
} TipoEventoSim;

/* Prioridades (maior = atendido antes): emergência > pedestre > veículo */
#define PRIO_BAIXA    0
#define PRIO_NORMAL   1
#define PRIO_PEDESTRE 2
#define PRIO_ALTA     3

typedef struct {
    TipoEventoSim   tipo;
    int             prioridade;
    int             via;        /* 0..num_vias-1, ou -1 se não se aplica */
    int             carro_id;   /* 0 se não se aplica                    */
    int             valor;      /* depende do tipo (ex.: tam. da fila)   */
    struct timespec ts;         /* CLOCK_REALTIME no momento da geração  */
} EventoSim;

/* ------------------------------------------------------------------ */
/* Dependências (implementadas pelos outros membros)                   */
/* ------------------------------------------------------------------ */

/* Insere evento na fila do controlador. NÃO bloqueia.
 * Retorna 0 em sucesso; != 0 se a fila estiver cheia/fechada. */
int  fila_eventos_publicar(const EventoSim *ev);

/* Registra linha no log (data/hora é responsabilidade do logger).
 * tipo: "INFO", "WARN", "ERRO", "CARRO", "SENSOR", "CENARIO"... */
void logger_registrar(const char *tipo, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

/* Lê parâmetro inteiro do arquivo de configuração; devolve 'padrao' se a
 * chave não existir. */
int  config_obter_int(const char *chave, int padrao);

/* ------------------------------------------------------------------ */
/* Utilitários de tempo (relógio monotônico, imune a ajuste de hora)   */
/* ------------------------------------------------------------------ */
/* O winpthreads (MinGW) mede o prazo de pthread_cond_timedwait pelo relogio
 * de tempo real: com CLOCK_MONOTONIC o prazo parece sempre vencido e as
 * threads entram em espera ocupada. No Windows usamos CLOCK_REALTIME. */
#ifdef _WIN32
#define SIM_CLOCK CLOCK_REALTIME
#else
#define SIM_CLOCK CLOCK_MONOTONIC
#endif

static inline void sim_agora(struct timespec *t)
{
    clock_gettime(SIM_CLOCK, t);
}

static inline struct timespec sim_somar_ms(struct timespec t, long ms)
{
    t.tv_sec  += ms / 1000;
    t.tv_nsec += (ms % 1000) * 1000000L;
    if (t.tv_nsec >= 1000000000L) { t.tv_sec++; t.tv_nsec -= 1000000000L; }
    return t;
}

static inline int sim_cmp(struct timespec a, struct timespec b)
{
    if (a.tv_sec != b.tv_sec) return a.tv_sec < b.tv_sec ? -1 : 1;
    if (a.tv_nsec != b.tv_nsec) return a.tv_nsec < b.tv_nsec ? -1 : 1;
    return 0;
}

/* Variável de condição que mede timeout pelo CLOCK_MONOTONIC */
static inline int sim_cond_init_mono(pthread_cond_t *c)
{
    pthread_condattr_t a;
    pthread_condattr_init(&a);
#ifndef _WIN32
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
#endif
    int r = pthread_cond_init(c, &a);
    pthread_condattr_destroy(&a);
    return r;
}

/* Lê parâmetro inteiro validando a faixa [min,max] (robustez/segurança:
 * valor inválido no arquivo de configuração cai no padrão e é logado). */
static inline int sim_int_cfg(const char *chave, int padrao, int min, int max)
{
    int v = config_obter_int(chave, padrao);
    if (v < min || v > max) {
        logger_registrar("WARN",
            "config: '%s'=%d fora da faixa [%d,%d]; usando padrao %d",
            chave, v, min, max, padrao);
        return padrao;
    }
    return v;
}

#endif /* CONTRATO_SIM_H */
