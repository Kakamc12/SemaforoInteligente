/* cli.h - menu e comandos do usuario */
#ifndef CLI_H
#define CLI_H

void cli_ajuda(void);
int  cli_executar(char *linha); /* altera 'linha'; devolve 1 para sair */
void cli_executar_laco(void);   /* le stdin ate "sair", EOF ou Ctrl+C */
void cli_interromper(void);     /* seguro dentro de tratador de sinal */
int  cli_interrompido(void);    /* 1 depois de cli_interromper */

#endif /* CLI_H */
