/*
 * gerador_carros.h - Gerador periódico de carros (Membro 2)
 *
 * Tarefa PERIÓDICA: a cada intervalo_ms cria um carro (thread) em uma via
 * sorteada. Usa prazo absoluto (CLOCK_MONOTONIC) para não acumular deriva.
 * Respeita max_carros: com o sistema cheio, bloqueia (sem espera ocupada)
 * até que algum carro termine.
 */
#ifndef GERADOR_CARROS_H
#define GERADOR_CARROS_H

typedef struct {
    int      intervalo_ms;          /* período de geração (50..60000)  */
    int      prob_emergencia_pct;   /* 0..100                          */
    unsigned semente;
} GeradorCfg;

/* Chaves: intervalo_gerador_ms, prob_emergencia_pct, semente */
void gerador_cfg_de_config(GeradorCfg *cfg);

int  gerador_iniciar(const GeradorCfg *cfg);  /* 0 ok, -1 erro */
void gerador_parar(void);                     /* sinaliza e faz join */

int  gerador_pausar(int pausar);              /* 1 pausa, 0 retoma */
int  gerador_definir_intervalo(int ms);       /* validado: 50..60000 */
int  gerador_total(void);                     /* carros gerados */

#endif /* GERADOR_CARROS_H */
