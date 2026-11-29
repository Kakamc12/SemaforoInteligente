# Arquitetura

## Threads e fluxo de eventos

    CLI (main) ----pedestre----------------------+
    aleatorio --pedestre/falhas/fluxo------------+
    cenario ----cria carros/falhas---+           |
    gerador ----cria carros------+   |           v
                                 v   v     fila de eventos     controlador
    carros (1 thread cada) --> sensor ---> (prioridade) -----> (1 thread)
       ^                        (thread periodica)                  |
       |                                                            v
       +----------- liberar / bloquear via <---- atuador ----> estado + display

    todos --> logger_registrar --> fila do logger --> thread de log --> logs/log.txt

## Sincronizacao

| Recurso | Protecao |
|---|---|
| fila de eventos | mutex + variavel de condicao (espera com prazo) |
| estado dos semaforos | mutex; as regras de intertravamento sao validadas nele |
| carros (contador, verde, filas) | mutex + variavel de condicao |
| fila do logger | mutex + variavel de condicao |
| estatisticas do controlador | mutex |

## Ciclo do controlador

    VERDE -> AMARELO -> VERMELHO TOTAL -> (VERDE da proxima via | PEDESTRE)
                                           PEDESTRE -> VERMELHO TOTAL

- O verde troca apos o tempo minimo se houver pedido de pedestre, ou demanda em
  outra via e a atual estiver vazia ou tiver atingido o tempo maximo.
- Emergencia em outra via encerra o verde na hora (passando pelo amarelo); o
  verde dela dura ate o veiculo sair. Ordem: bombeiro > ambulancia > policia.
- A travessia de pedestres nunca e interrompida.
- Via com sensor em falha e tratada como se tivesse carros (falha segura).

## Encerramento

cenario -> gerador -> carros (aguarda ativos == 0) -> sensor -> controlador
(fecha a fila e deixa tudo vermelho) -> logger (grava o que falta).
