/*
 * sensor.h - Sensores simulados (Membro 2)
 *
 *  - sensor_detectar(): chamado pela thread do carro ao chegar à linha de
 *    retenção; publica o evento para o controlador (produtor de eventos).
 *    Pode simular falha (probabilidade configurada ou falha forçada).
 *  - Thread do sensor: tarefa PERIÓDICA (lê o tamanho da fila de cada via a
 *    cada intervalo_ms) e também REATIVA (sensor_forcar_leitura() acorda a
 *    thread na hora, via variável de condição, sem esperar o período).
 */
#ifndef SENSOR_H
#define SENSOR_H

#include "contrato_sim.h"
#include "carro.h"

#define SENSOR_OK      0
#define SENSOR_ERR    (-1)   /* parâmetro inválido */
#define SENSOR_FALHA  (-2)   /* sensor falhou: carro não foi detectado */

typedef struct {
    int      intervalo_ms;   /* período da leitura das filas          */
    int      falha_pct;      /* 0..100: chance de falha por detecção  */
    unsigned semente;
} SensorCfg;

/* Chaves: intervalo_sensor_ms, falha_sensor_pct, semente */
void sensor_cfg_de_config(SensorCfg *cfg);

int  sensor_iniciar(const SensorCfg *cfg);   /* cria a thread; 0 ok */
void sensor_parar(void);                     /* sinaliza e faz join */

int  sensor_detectar(int via, int carro_id, TipoCarro tipo);
/* Sensor de sirene: avisa o controlador assim que a emergência se aproxima */
void sensor_anunciar_emergencia(int via, int carro_id, TipoCarro tipo);
int  sensor_forcar_leitura(void);            /* comando da CLI */
int  sensor_definir_falha(int via, int ativa);  /* injeção de falha */

/* Publica evento na fila do controlador (contabiliza descartes). */
void sim_publicar_evento(TipoEventoSim tipo, int prio, int via,
                         int carro_id, int valor);

int  sensor_leituras(void);     /* nº de leituras de fila realizadas */
int  sensor_descartados(void);  /* eventos perdidos (fila cheia)     */

#endif /* SENSOR_H */
