# Semaforo Inteligente (Mini SO - SO II)

Simulacao de um cruzamento com semaforo inteligente em C11 + POSIX threads.
Cada carro e uma thread; sensores, gerador, controlador e logger rodam
concorrentemente e se comunicam por uma fila de eventos com prioridade
(bombeiro > ambulancia > policia > pedestre > veiculo).

## Execucao principal: `semaforo_grafico` (janela grafica, Windows e Linux)

No Windows usa DirectX 11; no Linux, X11 + OpenGL (pacotes `libx11-dev` e
`libgl-dev`). No Linux: `make run_grafico`.

CLion: recarregar o CMake, escolher o alvo `semaforo_grafico` e executar.

A cena roda sozinha, sem controles e sem console: quatro vias,
transito aleatorio, pedestres, viaturas, ambulancias, bombeiros e falhas de
sensor (ponto laranja piscando sobre o semaforo). Fechar a janela encerra o
programa. O log e gravado em `logs/log.txt`.

O painel a direita mostra em tempo real veiculos, fila por via, pedestres,
eventos do controlador, emergencias, falhas de sensor e um grafico com os
carros esperando no ultimo minuto.

## Versao de terminal: `semaforo` (menu textual, Linux)

O enunciado exige menu textual e C sobre Linux; e esta versao.

    make
    ./semaforo [--config ARQ] [--log ARQ] [--cenario ARQ]

Sem opcoes, usa `config/config.txt` e `logs/log.txt`.

| Comando | Efeito |
|---|---|
| `status` | estado atual, desenho e contadores |
| `desenho on\|off` | desenho automatico |
| `carro <via>` | cria um carro |
| `ambulancia <via>` / `policia <via>` / `bombeiro <via>` | veiculo de emergencia |
| `rajada <via> <n>` | cria de 1 a 50 carros |
| `pedestre` | pede a travessia de pedestres |
| `falha <via>` / `restaura <via>` | falha do sensor |
| `ler` | forca a leitura dos sensores |
| `pausar` / `retomar` / `intervalo <ms>` | controle do gerador |
| `cenario <arquivo>` | executa um roteiro, ex.: `config/cenario.txt` |
| `esperar <ms>` | pausa a entrada |
| `sair` | encerramento ordenado (tambem Ctrl+C no Linux) |

## Como testar

Seguir `docs/roteiro_demo.md` e conferir o log. Um log de execucao de teste esta
em `logs/log_execucao_teste.txt`.

## Modo aleatorio

Com `modo_aleatorio=1` em `config/config.txt`, pedestres, falhas de sensor e a
intensidade do fluxo sao sorteados. `semente=0` muda a cada execucao. Na versao
de terminal, `modo_aleatorio=0` deixa o controle todo com o usuario. A janela
grafica e sempre aleatoria.

## Atendimento ao enunciado (na ordem do PDF)

| Item | Onde esta |
|---|---|
| 1.1 Tarefas: monitoramento, atuacao, servico | `sensor.c`, `carro.c`, `controlador.c`, `atuador.c`, `logger.c`, `cli.c` |
| 1.2 Atendimento de eventos com prioridade | `fila_eventos.c`, `controlador.c` |
| 2.1 Comunicacao entre tarefas | fila de eventos e fila do logger |
| 2.2 Sincronizacao | mutex e variaveis de condicao |
| 3.1 Configuracao | `config/config.txt`, `config.c` |
| 3.2 Log | `logger.c`, `logs/log_execucao_teste.txt` |
| 4 Seguranca | `seguranca.c`, permissoes em `logger.c` |
| 5 Interface | `cli.c` (ver estado, comandos, encerrar) |
| 6 Cenario | cruzamento com semaforo |
| 7 Entregaveis | este README, `config/`, `logs/`, `docs/relatorio.md` |

## Organizacao

    include/, src/   modulos (ver docs/arquitetura.md)
    compat/          funcoes POSIX ausentes no MinGW
    config/          config.txt e cenario.txt
    logs/            logs de execucao
    docs/            relatorio, arquitetura e roteiro da demonstracao

## Seguranca

- Toda entrada (comandos, configuracao, cenario) e validada; o que e invalido e
  recusado e registrado no log.
- `cenario` digitado na CLI so aceita caminho relativo, sem `..`.
- Caracteres de controle sao filtrados antes de ir para o log.
- O log e aberto com permissao apenas para o dono (0600, sem seguir link
  simbolico). No Windows vale a ACL da pasta.

## Compilar em qualquer IDE (CMake Presets)

Requisitos: CMake 3.21+ e, no Windows, MinGW-w64 (`gcc` e `mingw32-make` no PATH). O MSVC não é suportado.

```
cmake --preset windows-debug        # no Linux: linux-debug
cmake --build --preset windows-debug
cmake --build --preset windows-debug --target run_grafico    # ou run_terminal
```

- **VS Code:** instale as extensões recomendadas e escolha o preset.
- **Visual Studio:** "Abrir pasta" e escolha o preset MinGW.
- **CLion:** habilite o preset em Settings > Build, Execution, Deployment > CMake.
