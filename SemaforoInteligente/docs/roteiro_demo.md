# Roteiro da demonstracao (5 a 8 min)

1. **Compilar** (1 min): `make`. No Windows, mostrar tambem o `semaforo_grafico`.
2. **Iniciar** (30 s): com `modo_aleatorio=0` no config.txt, `./semaforo`.
   Mostrar o desenho e as trocas de sinal.
3. **Operacao normal** (1 min): `status`; `rajada 1 5`; ver a via 1 ganhar o verde.
4. **Pedestre** (1 min): `pedestre`; amarelo, vermelho total, SIGA, PARE.
5. **Emergencia** (1 min): `ambulancia 1` com a via 0 aberta; o verde troca antes
   do tempo minimo. Para a prioridade: `pedestre`, esperar o SIGA e digitar
   `policia 0` e `bombeiro 1`; o bombeiro e atendido primeiro.
6. **Falha simulada** (1 min): `falha 1`; `status` mostra SENSOR EM FALHA e a via
   continua sendo atendida; `restaura 1`.
7. **Excecoes e seguranca** (1 min): `rajada 0 50` (limite de carros);
   `carro 9`, `voar`, `cenario ../x` (recusados).
8. **Roteiro automatico** (opcional): `cenario config/cenario.txt`.
9. **Encerrar** (30 s): `sair`; mostrar `ativos=0` e o resumo em `logs/log.txt`.

Dica: `desenho off` reduz a saida enquanto se digita.
