# Semáforo Inteligente — Mini Sistema Operacional de Controle

**Disciplina:** Sistemas Operacionais II
**Alunos:** ______________________________________________
**Data:** ____/____/______

## 1. Descrição do cenário

O sistema controla um cruzamento de ruas com semáforos para veículos e travessia
de pedestres. Não é uma das sugestões do enunciado, mas segue a mesma ideia: um
sistema de controle com tarefas concorrentes, eventos e registro em arquivo.

O cruzamento tem de 1 a 4 vias (configurável). Cada carro é uma thread que se
aproxima, entra na fila da sua via, espera o sinal verde, atravessa e sai. Há
quatro tipos de veículo: comum, ambulância, polícia e bombeiro. Sensores
simulados informam o controlador, que decide qual via abre, quando atender os
pedestres e como reagir a emergências e falhas.

Regras de negócio:

- no máximo uma via fora do vermelho por vez;
- o ciclo de cada via é vermelho → verde → amarelo → vermelho;
- pedestres só atravessam com todas as vias no vermelho;
- há um limite de carros simultâneos (`max_carros`);
- uma via cujo sensor falhou continua sendo atendida.

O programa é escrito em C11 com POSIX threads. A interface exigida é o menu
textual (`semaforo`). Como funcionalidade extra, existe uma visualização
gráfica (`semaforo_grafico`), disponível apenas no Windows, que não altera a
lógica de controle: ela só lê o estado da simulação. Um painel lateral mostra
estatísticas em tempo real (diagnóstico do sistema): veículos, fila por via,
eventos tratados e pendentes, emergências, falhas de sensor e o histórico de
carros esperando no último minuto.

## 2. Arquitetura e tarefas

O processo principal funciona como o "núcleo" do mini SO: carrega a
configuração, cria os recursos, inicia as tarefas, atende a interface e, no
final, encerra tudo em ordem.

| Tarefa (thread) | Categoria | Comportamento | Arquivo |
|---|---|---|---|
| Sensor | monitoramento | periódica e reativa (leitura forçada) | `sensor.c` |
| Carros (uma por veículo) | monitoramento | reativa ao sinal verde | `carro.c` |
| Gerador de carros | monitoramento | periódica | `gerador_carros.c` |
| Controlador | atuação | reativa à fila de eventos e a prazos | `controlador.c` |
| Logger | serviço | reativa à fila de linhas | `logger.c` |
| Acontecimentos aleatórios | serviço | temporizada | `aleatorio.c` |
| Cenário roteirizado | serviço | temporizada | `cenario.c` |
| Interface (thread principal) | serviço | reativa a comandos | `cli.c`, `main.c` |

O atuador (`atuador.c`) é chamado pelo controlador: ele valida a mudança no
estado, libera ou bloqueia os carros da via, registra no log e atualiza o
desenho.

Módulos de apoio: `fila_eventos.c` (comunicação), `estado.c` (estado protegido e
intertravamento), `config.c`, `seguranca.c` e `display.c`.

Fluxo principal:

    carro chega -> sensor detecta -> fila de eventos -> controlador decide
      -> atuador muda a luz -> estado + carros liberados -> carro atravessa
      -> evento "saiu" -> fila de eventos -> controlador

O fluxo é um ciclo: as tarefas dependem umas das outras para progredir, e não
apenas imprimem mensagens independentes.

## 3. Mecanismo de atendimento dos eventos

### 3.1. Fila com prioridade

Os eventos passam por uma fila limitada (256 posições) em memória. O
controlador sempre retira o evento de maior prioridade; entre eventos de mesma
prioridade vale a ordem de chegada (FIFO).

| Prioridade | Evento |
|---|---|
| 5 | emergência de bombeiro |
| 4 | emergência de ambulância |
| 3 | emergência de polícia; falha de sensor |
| 2 | pedido de pedestre |
| 1 | carro chegou; sensor restaurado; fim de cenário |
| 0 | leitura periódica de fila; carro saiu |

Se a fila estiver cheia, um evento mais urgente substitui o menos urgente; caso
contrário o novo evento é descartado e o descarte é registrado no log.

Como a fila reordena eventos, uma notícia antiga de sensor poderia ser tratada
depois de uma nova. Cada evento carrega o instante em que foi gerado, e o
controlador ignora informações de sensor já superadas.

### 3.2. Política do controlador

O controlador é uma máquina de estados:

    VERDE -> AMARELO -> VERMELHO TOTAL -> (próximo VERDE | PEDESTRE)
                                           PEDESTRE -> VERMELHO TOTAL

- O verde dura no mínimo `tempo_verde_min_ms`. Depois disso, troca se houver
  pedido de pedestre, ou demanda em outra via estando a atual vazia ou no tempo
  máximo (`tempo_verde_max_ms`), o que evita que uma via fique esperando para
  sempre.
- Emergências têm precedência sobre o verde mínimo. Entre várias, é atendida a
  mais urgente (bombeiro > ambulância > polícia) e, no empate, a mais antiga.
- **Preempção pela sirene:** o controlador é avisado quando o veículo de
  emergência começa a se aproximar, e não só quando chega ao semáforo. A via vai
  sendo liberada durante o trajeto.
- **Passagem na fila:** na mesma via, a emergência entra no cruzamento antes dos
  carros comuns, mesmo tendo chegado depois (eles "encostam").
- O segundo aviso do mesmo veículo, na linha de retenção, é reconhecido pelo
  identificador e não é contado de novo.
- O verde de emergência permanece até o veículo sair do cruzamento. Se o aviso
  de saída se perder, um teto de quatro vezes `tempo_emergencia_ms` impede que o
  sinal fique preso.
- A travessia de pedestres nunca é interrompida, nem por emergência.
- Via com sensor em falha é tratada como se tivesse carros (falha segura).
- O vermelho total é aumentado automaticamente quando necessário para que quem
  entrou no fim do verde termine de atravessar.

### 3.3. Periodicidade sem espera ocupada

Não há laços de espera ocupada nem `sleep()` para controlar o tempo das
tarefas. O sensor, o gerador, o cenário, o controlador e a tarefa aleatória usam
`pthread_cond_timedwait` com prazo absoluto. Isso evita o acúmulo de atraso nas
tarefas periódicas e permite acordá-las imediatamente para encerrar ou reagir a
um comando.

## 4. Comunicação e sincronização

### 4.1. Comunicação

- **Fila de eventos em memória:** sensores, carros, cenário e interface enviam
  eventos ao controlador.
- **Fila do logger:** todas as tarefas enviam linhas à thread de log, sem
  esperar o disco.
- **Estado compartilhado:** o controlador escreve e a interface e a janela leem
  uma cópia consistente (`estado_copiar`).

### 4.2. Sincronização e problemas evitados

| Mecanismo | Onde | Problema evitado |
|---|---|---|
| mutex + variável de condição | fila de eventos | perda de eventos, corrida entre produtores e espera ocupada do consumidor |
| mutex | estado dos semáforos | duas vias verdes ao mesmo tempo; leitura de estado pela metade |
| mutex + variável de condição | carros | ultrapassar `max_carros`; contador errado no encerramento; carro entrar no vermelho |
| senha e urgência por via | carros | carro comum furar a fila; emergência presa atrás de carros comuns |
| mutex + variável de condição | sensor, gerador, cenário, aleatório | acordar a tarefa na hora para parar, pausar ou forçar leitura |
| mutex + variável de condição | logger | linhas misturadas no arquivo |
| mutex | desenho e estatísticas | saída embaralhada e contadores inconsistentes |

A verificação do limite de carros e o incremento do contador são feitos sob o
mesmo lock, como uma única operação. O carro só entra no cruzamento se o sinal
estiver verde no momento da entrada.

### 4.3. Encerramento seguro

Ordem: acontecimentos aleatórios → cenário → gerador → carros (aguarda o
contador de ativos chegar a zero) → sensor → controlador (fecha a fila e deixa
tudo vermelho) → logger (grava o que falta). Assim nenhuma tarefa usa um recurso
já liberado. `Ctrl+C` no Linux segue o mesmo caminho.

## 5. Arquivos utilizados

### 5.1. Configuração (`config/config.txt`)

Formato `chave=valor`, com comentários iniciados por `#`. Principais chaves:

| Chave | Significado |
|---|---|
| `num_vias`, `max_carros` | tamanho do cruzamento e limite de carros |
| `intervalo_sensor_ms`, `falha_sensor_pct` | período e confiabilidade do sensor |
| `intervalo_gerador_ms`, `prob_emergencia_pct` | fluxo e frequência de emergências |
| `tempo_verde_min_ms`, `tempo_verde_max_ms` | duração do verde |
| `tempo_amarelo_ms`, `tempo_vermelho_total_ms` | transição |
| `tempo_pedestre_ms`, `tempo_emergencia_ms` | travessia e emergência |
| `modo_aleatorio` | liga os acontecimentos aleatórios |
| `semente` | 0 gera uma execução diferente a cada vez; outro valor repete os sorteios |

Chaves desconhecidas, linhas mal formadas e valores fora da faixa são
registrados no log, e o valor padrão é usado. A falta do arquivo não impede o
programa de rodar.

O roteiro `config/cenario.txt` dispara situações em instantes definidos, para
repetir uma demonstração.

### 5.2. Log (`logs/log.txt`)

Cada linha tem data, hora com milissegundos, tipo e mensagem:

    [2026-11-29 14:49:29.072] [SINAL  ] via 1: VERDE

Tipos: `INFO`, `WARN`, `ERRO`, `SINAL`, `SENSOR`, `CARRO`, `CENARIO`, `ALEAT` e
`COMANDO`. Ficam registrados os comandos recebidos, os recusados, os
acionamentos, o limite atingido, as falhas simuladas e o resumo final. O arquivo
`logs/log_execucao_teste.txt` é o log de uma execução de teste.

## 6. Medida de segurança implementada

1. **Validação de entradas** (comandos, configuração e cenário): números são
   convertidos com verificação completa e faixa; comandos desconhecidos,
   argumentos a mais e linhas longas são recusados. Evita comportamento
   indefinido e parâmetros que travariam o sistema.
2. **Restrição de caminho:** o comando `cenario` só aceita caminho relativo, sem
   `..` e sem caracteres fora de uma lista permitida. Evita a leitura de
   arquivos fora do projeto.
3. **Proteção do log:** caracteres de controle são substituídos antes da
   gravação, o que impede forjar linhas. No Linux o arquivo é criado com
   permissão 0600 e `O_NOFOLLOW`, evitando leitura por outros usuários e escrita
   através de um link simbólico. No Windows vale a permissão da pasta.

## 7. Interface com o usuário

O menu textual (`cli.c`) atende os três pontos pedidos:

- **Ver o estado:** `status` mostra uma linha de resumo (via aberta, pedestre,
  sensores em falha, vagas livres), o desenho do cruzamento e os contadores.
- **Enviar comandos:** criar veículos e emergências, pedir travessia, injetar e
  restaurar falhas, forçar leitura, controlar o gerador e rodar um cenário.
- **Encerrar com segurança:** `sair`, fim da entrada ou `Ctrl+C` no Linux seguem
  a ordem descrita em 4.3.

A interface roda no processo principal e se comunica com as demais tarefas pelas
filas e funções protegidas por mutex.

## 8. Decisões técnicas, dificuldades e melhorias

### 8.1. Decisões

- Uma thread por carro, para que o ciclo de vida das threads seja visível.
- Intertravamento no módulo de estado, e não só no controlador: um erro de
  decisão não consegue abrir duas vias.
- Apenas uma via verde por vez, mesmo com quatro vias, privilegiando segurança.
- Log assíncrono, para que o disco não atrase o controle.

### 8.2. Dificuldades

- O carro reservava a vez de entrar enquanto o sinal estava verde e entrava
  mesmo depois de ele fechar. A entrada passou a conferir o sinal no momento
  exato.
- O log mostrava carros entrando antes da linha "VERDE", porque o atuador
  liberava a via antes de registrar.
- No Windows (winpthreads), `pthread_cond_timedwait` mede o prazo pelo relógio
  de tempo real; com o relógio monotônico as threads ficavam em espera ocupada.
- Na janela gráfica, a carroceria dos carros sumia porque a biblioteca gráfica descartava
  os triângulos espelhados.

### 8.3. Testes

- Execuções completas conferidas pelo log: nenhuma entrada de carro com a via
  fora do verde.
- Prioridade: com polícia e bombeiro esperando, o bombeiro é atendido primeiro;
  uma viatura atrás de oito carros atravessa antes deles.
- Encerramento: o resumo final registra `ativos=0`.
- Exceções: limite de carros, comando inválido, via inexistente, caminho
  recusado e falha de sensor.

O desenvolvimento e os testes foram feitos no Windows com MinGW. A validação no
Linux, plataforma exigida pelo enunciado, ainda precisa ser feita.

### 8.4. Melhorias possíveis

- Abrir ao mesmo tempo vias que não conflitam.
- Conversões à esquerda e à direita.
- Ajustar o tempo de verde conforme o tamanho das filas.
- Separar a interface em outro processo, com sockets locais.
- Perfil de operador para restringir comandos de falha.
