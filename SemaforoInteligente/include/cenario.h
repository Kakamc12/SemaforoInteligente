/*
 * cenario.h - Injetor de cenário roteirizado 
 *
 * Lê um script (config/cenario.txt) e, em uma thread própria, dispara cada
 * passo no instante indicado (ms desde o início). Serve para demonstrar
 * situações excepcionais de forma repetível: emergência, falha de sensor,
 * rajada de carros acima do limite, pausa do gerador.
 *
 * Formato (uma instrução por linha, '#' começa comentário):
 *   <t_ms> CARRO <via> [EMERG]
 *   <t_ms> RAJADA <via> <n>            (1..50 carros de uma vez)
 *   <t_ms> EMERGENCIA <via>
 *   <t_ms> FALHA_SENSOR <via>
 *   <t_ms> RESTAURA_SENSOR <via>
 *   <t_ms> PAUSAR_GERADOR | RETOMAR_GERADOR
 *   <t_ms> FIM
 *
 * Linhas inválidas são rejeitadas com log de ERRO (número da linha) e o
 * restante do script continua válido (robustez / validação de entrada).
 */
#ifndef CENARIO_H
#define CENARIO_H

#define CENARIO_MAX_PASSOS 128

/* Lê e valida o script. Retorna nº de passos válidos (>=0) ou -1 se o
 * arquivo não puder ser aberto, -2 se já houver cenário em execução. */
int  cenario_carregar(const char *caminho);

int  cenario_iniciar(void);     /* 0 ok, -1 sem passos/já iniciado */
void cenario_parar(void);       /* interrompe e faz join (idempotente) */
int  cenario_terminou(void);    /* 1 se o script chegou ao fim */

int  cenario_passos(void);      /* passos válidos carregados */
int  cenario_linhas_invalidas(void);

#endif /* CENARIO_H */
