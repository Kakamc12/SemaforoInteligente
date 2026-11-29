#ifndef STUBS_MEMBRO2_H
#define STUBS_MEMBRO2_H
#include "contrato_sim.h"
int  stub_fila_receber(EventoSim *out);
void stub_fila_fechar(void);
int  stub_logger_abrir(const char *caminho);
void stub_logger_fechar(void);
#endif
