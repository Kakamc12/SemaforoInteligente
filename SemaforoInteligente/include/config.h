/*
 * config.h - arquivo de configuracao no formato chave=valor (inteiros)
 *
 * Carregar ANTES de criar as threads: depois disso a tabela e somente leitura.
 * config_obter_int() esta declarada em contrato_sim.h. As faixas sao
 * validadas por quem consome a chave (sim_int_cfg).
 */
#ifndef CONFIG_H
#define CONFIG_H

#include "contrato_sim.h"

/* Devolve o numero de linhas invalidas (>= 0) ou -1 se o arquivo nao abrir;
 * nos dois casos os valores padrao valem para o que faltar. */
int config_carregar(const char *caminho);

#endif /* CONFIG_H */
