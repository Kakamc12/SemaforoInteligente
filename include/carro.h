/*
 * carro.h - Threads de carro e controle da população
 *
 * Cada carro é uma thread POSIX com ciclo de vida:
 *   criada -> APROXIMANDO -> AGUARDANDO (sensor_detectar) -> ATRAVESSANDO
 *          -> FINALIZADA (ou ABORTADA se o sistema encerrar antes)
 *
 * Este módulo também é o dono do contador carros_ativos, usado pelo
 * encerramento seguro (carros_aguardar_zero) e do limite max_carros.
 *
 * Sincronização: um mutex + uma variável de condição (relógio monotônico).
 * O mutex protege contador de carros, filas por via e sinal verde; a
 * condição acorda carros esperando o verde, o gerador esperando vaga e quem
 * espera o contador chegar a zero.
 */
#ifndef CARRO_H
#define CARRO_H

#define MAX_VIAS        4     /* número máximo de vias do cruzamento */
#define MAX_CARROS_LIM  400   /* teto máximo de carros que podem ser gerados */

/* qualquer valor diferente de CARRO_NORMAL é veículo de emergência */
typedef enum {
    CARRO_NORMAL = 0, CARRO_AMBULANCIA, CARRO_POLICIA, CARRO_BOMBEIRO
} TipoCarro;

/* prioridade entre emergências: bombeiro (3) > ambulância (2) > polícia (1) */
static inline int carro_urgencia(TipoCarro t)
{
    return t == CARRO_BOMBEIRO ? 3 : t == CARRO_AMBULANCIA ? 2 : t == CARRO_POLICIA ? 1 : 0;
}

static inline const char *carro_tipo_str(TipoCarro t)
{
    return t == CARRO_BOMBEIRO ? "bombeiro" : t == CARRO_AMBULANCIA ? "ambulancia"
         : t == CARRO_POLICIA  ? "policia"  : "normal";
}

typedef enum {
    CARRO_APROXIMANDO, CARRO_AGUARDANDO, CARRO_ATRAVESSANDO,
    CARRO_FINALIZADO,  CARRO_ABORTADO
} EstadoCarro;

typedef struct {
    int      max_carros;            /* carros simultâneos (limite)          */
    int      num_vias;              /* 1..MAX_VIAS                          */
    int      tempo_aproximacao_ms;  /* viagem até a linha de retenção       */
    int      tempo_travessia_ms;    /* tempo para cruzar com sinal verde    */
    int      headway_ms;            /* intervalo mínimo entre 2 carros/via  */
    unsigned semente;               /* semente do jitter pseudo-aleatório   */
} CarrosCfg;

typedef struct {
    int criados, finalizados, abortados, negados_limite, ativos;
} CarrosStats;

/* Foto de um carro ativo (usada pela janela grafica) */
typedef struct {
    int         id, via;
    TipoCarro   tipo;
    EstadoCarro estado;
    int         senha;     /* ordem de chegada na fila da via        */
    float       progresso; /* 0..1 da viagem enquanto APROXIMANDO    */
} CarroInfo;

/* Copia ate 'max' carros ativos; devolve quantos copiou (thread-safe) */
int carros_listar(CarroInfo *out, int max);

/* Retornos de carro_criar() (valores negativos = erro) */
#define CARRO_ERR_PARAM   (-1)
#define CARRO_ERR_LIMITE  (-2)   /* limite de carros atingido */
#define CARRO_ERR_PARADO  (-3)   /* sistema encerrando        */
#define CARRO_ERR_THREAD  (-4)   /* pthread_create falhou     */

/* Preenche cfg lendo o arquivo de configuração (com validação de faixa).
 * Chaves: max_carros, num_vias, tempo_aproximacao_ms, tempo_travessia_ms,
 *         headway_ms, semente */
void carros_cfg_de_config(CarrosCfg *cfg);

int  carros_init(const CarrosCfg *cfg);      /* 0 ok, -1 inválido/em uso */
void carros_destruir(void);                  /* chamar após aguardar_zero */

/* Cria uma thread de carro (detached). Devolve id (>0) ou CARRO_ERR_*.
 * Verifica e incrementa carros_ativos atomicamente (max_carros). */
int  carro_criar(int via, TipoCarro tipo);

/* Sinal verde por via, comandado pelo controlador/atuador. */
void carros_liberar_via(int via);
void carros_bloquear_via(int via);

/* Consultas (thread-safe) */
int  carros_ativos(void);
int  carros_aguardando(int via);
int  carros_num_vias(void);
int  carros_max(void);
void carros_estatisticas(CarrosStats *out);
const char *carro_estado_str(EstadoCarro e);

/* Bloqueia até haver vaga (ativos < max). Retorna 0 com vaga, -1 se o
 * sistema está encerrando ou *cancelar != 0 (flag do chamador). */
int  carros_aguardar_vaga(const int *cancelar);
void carros_notificar(void);   /* acorda esperas (após mudar uma flag) */

/* Encerramento seguro */
void carros_encerrar(void);                  /* proíbe novos; acorda todos */
int  carros_aguardar_zero(int timeout_ms);   /* 0 ok, -1 timeout (<0 = inf) */

#endif /* CARRO_H */
