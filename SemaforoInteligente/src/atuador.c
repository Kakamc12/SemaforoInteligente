/* atuador.c - muda as luzes e chama o display */
#define _POSIX_C_SOURCE 200809L
#include "atuador.h"

#include "display.h"
#include "estado.h"

int atuador_mudar_via(int via, Cor cor)
{
    /* ao fechar, os carros param ANTES de o estado mudar; ao abrir, so andam
     * DEPOIS de o intertravamento aceitar */
    if (cor != COR_VERDE) carros_bloquear_via(via);
    if (estado_definir_via(via, cor) != 0) {
        logger_registrar("ERRO", "intertravamento: via %d -> %s recusado", via, cor_str(cor));
        return -1;
    }
    logger_registrar("SINAL", "via %d: %s", via, cor_str(cor)); /* antes de liberar: log em ordem */
    if (cor == COR_VERDE) {
        carros_liberar_via(via);
        display_atualizar();
    }
    return 0;
}

int atuador_pedestre(int verde)
{
    if (estado_definir_pedestre(verde) != 0) {
        logger_registrar("ERRO", "intertravamento: pedestre recusado (via aberta)");
        return -1;
    }
    logger_registrar("SINAL", "pedestre: %s", verde ? "SIGA" : "PARE");
    if (verde) display_atualizar();
    return 0;
}

void atuador_tudo_vermelho(void)
{
    for (int v = 0; v < MAX_VIAS; v++) carros_bloquear_via(v);
    estado_tudo_vermelho();
    logger_registrar("SINAL", "cruzamento em vermelho total");
}
