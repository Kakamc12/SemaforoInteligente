/*
 * controlador.h - thread que consome a fila e decide as fases do cruzamento
 *
 * Prioridades: emergencia (bombeiro > ambulancia > policia) > pedestre >
 * veiculos. O verde de uma emergencia dura ate o veiculo sair do cruzamento,
 * no maximo 4x emergencia_ms (caso o aviso de saida se perca). Sem outra
 * emergencia esperando, dura no minimo emergencia_ms.
 * A thread fica bloqueada na fila (variavel de condicao) ate chegar um evento
 * ou vencer o prazo da fase atual: nao ha espera ocupada.
 */
#ifndef CONTROLADOR_H
#define CONTROLADOR_H

typedef struct {
    int verde_min_ms;
    int verde_max_ms;
    int amarelo_ms;
    int vermelho_total_ms; /* limpeza do cruzamento entre fases */
    int pedestre_ms;
    int emergencia_ms; /* verde garantido para a emergencia */
} ControladorCfg;

typedef struct {
    int eventos, trocas, pedestres, emergencias;
} ControladorStats;

/* Chaves: tempo_verde_min_ms, tempo_verde_max_ms, tempo_amarelo_ms,
 *         tempo_vermelho_total_ms, tempo_pedestre_ms, tempo_emergencia_ms */
void controlador_cfg_de_config(ControladorCfg *cfg);

/* Requer fila_eventos_init(), estado_init() e carros_init() antes. */
int  controlador_iniciar(const ControladorCfg *cfg); /* 0 ok, -1 erro */
void controlador_parar(void); /* fecha a fila, faz join e deixa tudo vermelho */
void controlador_estatisticas(ControladorStats *out);

#endif /* CONTROLADOR_H */
