# Trabalho Prático 3 — Simulador concorrente

## Identificação

- **Autor:** Tomás Filipe Corrente Rocha a22509631
- **Repositório GitHub:** https://github.com/TomasfcRocha/SO3.git

## Arquitetura e lançamento das threads

O `ossim` inicializa as filas, o servidor UNIX, a tabela de frames e o estado de
swap antes de criar as threads. Em seguida lança um `command_worker`, um
`block_worker` e exatamente `--cores N` workers `core_worker`, numerados de `0`
a `N-1`. O thread principal aguarda um sinal de terminação; no encerramento
acorda cores à espera, junta todos os workers e liberta os recursos.

- O `command_worker` aceita ligações e processa pedidos das aplicações. Os
  pedidos `RUN` entram na `ready_queue` e os `BLOCK` na `blocked_queue`.
- Cada `core_worker` mantém a sua PCB corrente e avança o burst atribuído a esse
  core. Quando fica sem trabalho, espera pela condição associada à `ready_queue`.
- O `block_worker` atualiza o tempo restante dos processos bloqueados e devolve
  os que terminaram a E/S à fila de comandos, para receberem o próximo pedido.

## Sincronização

As filas, PCBs, tabela de frames, PTEs, swap e estatísticas são partilhados pelos
workers e protegidos por `state_lock`, um `pthread_mutex_t`. As rotinas de
escalonamento, acesso a páginas, aceitação de pedidos e conclusão de bloqueios
são chamadas enquanto o mutex está adquirido; assim, operações sobre estruturas
relacionadas não observam estados intermédios. Os acessos de socket são
não-bloqueantes, evitando que a leitura de um cliente retenha o mutex à espera
de dados.

`ready_cond` é uma variável de condição associada ao mesmo mutex. O worker de
comandos sinaliza quando acrescenta trabalho à fila e os cores usam
`pthread_cond_wait` num ciclo que confirma novamente a condição após acordar.
O broadcast também permite acordar mais do que um core quando existe trabalho
para vários CPUs. O bloqueio por condição evita polling dos cores ociosos; o
`block_worker` usa uma espera periódica curta para medir o tempo de E/S.

Um mutex global foi preferido a vários locks ou a um `rwlock` porque as operações
críticas atualizam conjuntamente filas, PCBs e tabelas de memória. A opção
simplifica a ordem de aquisição e evita deadlocks; em contrapartida, serializa
essas secções e limita o paralelismo durante o tratamento de páginas. Locks mais
finos ou `rwlocks` poderiam aumentar o paralelismo, mas exigiriam definir e
respeitar uma ordem global de aquisição e distinguir cuidadosamente leituras de
atualizações.

## Algoritmos

- **FIFO:** executa cada burst sem preempção e despacha pela ordem de chegada.
- **RR:** usa uma fatia de 500 ms e coloca no fim da fila o burst que não
  terminou nessa fatia.
- **MLFQ:** usa três níveis com fatias de 250, 500 e 1000 ms. `nice <= -5`
  começa no nível de maior prioridade, `nice >= 5` no nível mais baixo e os
  restantes valores no nível intermédio. Esgotar a fatia rebaixa um nível;
  concluir E/S promove um nível.
- **VM_FIFO:** escolhe a frame ocupada há mais tempo.
- **VM_RANDOM:** escolhe aleatoriamente uma das frames ocupadas.
- **VM_LRU:** escolhe a página com o acesso mais antigo.
- **VM_NRU:** escolhe pela classe `(referenced, dirty)` mais baixa; se todas as
  páginas estiverem referenciadas, limpa os bits de referência antes de escolher.
- **VM_CLOCK:** percorre as frames circularmente, limpa bits de uso e escolhe a
  primeira frame encontrada com o bit limpo.

Uma página escrita é marcada como suja e é guardada em swap quando expulsa. A
PTE mantém o estado de cópia em swap depois de um `swap-in`, permitindo voltar a
carregar a página caso seja expulsa limpa mais tarde.

## Síntese aplicada dos algoritmos

Para comparar o escalonamento, executam-se `core-a.csv`, `core-b.csv` e
`core-c.csv` em simultâneo, com dois cores, mantendo a carga igual e mudando
apenas `--sched`. Em **FIFO**, os bursts seguem a ordem de chegada e não são
preemptados por quantum; em **RR**, observa-se a alternância após cada fatia de
500 ms; em **MLFQ**, os níveis iniciais dependem de `nice`, esgotar a fatia
(250/500/1000 ms) baixa o nível e terminar E/S sobe-o. Os logs de dispatch,
preempção e promoção permitem relacionar estas decisões com cada aplicação.

Para a memória, usa-se `memory.csv` com 8 páginas virtuais e 3 frames, mudando
apenas `--vm`. **FIFO** escolhe a página residente há mais tempo; **RANDOM**
pode escolher vítimas diferentes em cada execução; **LRU** escolhe a menos
recentemente acedida; **NRU** favorece páginas não referenciadas e limpas; e
**CLOCK** dá uma segunda oportunidade às páginas com bit de uso ativo. Nos logs,
acompanha-se a página expulsa, as faltas e o `swap`: uma vítima suja pode exigir
`swap-out`. A comparação deve explicar as decisões observadas, não afirmar que
um algoritmo é sempre melhor; os resultados dependem da sequência de acessos e
dos parâmetros.

### Exemplos concretos dos logs

Os excertos seguintes foram retirados das execuções `ossim-20261212-130732.log`
(`RR`/`LRU`) e `ossim-20261212-130805.log` (`RR`/`FIFO`). Os PID e tempos são
específicos dessas execuções e podem mudar noutras; o que importa é a decisão
registada e a forma de a interpretar.

No primeiro excerto, os dois cores recebem trabalho praticamente ao mesmo
tempo, e o core 0 volta a escalonar ao fim de cerca de 510 ms, ilustrando a
fatia de 500 ms do `RR`:

```text
[Core 1] Dispatch PID 118709 (level=0, sched=RR) at 115 ms
[Core 0] Dispatch PID 118710 (level=1, sched=RR) at 115 ms
[Core 0] Preempt PID 118710 (level=1) at 625 ms
[Core 0] Dispatch PID 118711 (level=2, sched=RR) at 625 ms
```

No excerto seguinte, o `LRU` expulsa a página indicada; `dirty=1` mostra que
estava alterada. A linha de estatísticas no fim dessa execução regista duas
operações de `swap-out` e duas de `swap-in`:

```text
[VM LRU] Evict frame 1: PID 118712 VPN 1 dirty=1
LRU stats: accesses=10 faults=10 swap-in=2 swap-out=2 fault-rate=1.000
```

Uma execução com `FIFO` regista, por exemplo, a expulsão da VPN 1 da frame 1,
também marcada como suja:

```text
[VM FIFO] Evict frame 1: PID 118791 VPN 1 dirty=1
FIFO stats: accesses=10 faults=10 swap-in=2 swap-out=2 fault-rate=1.000
```

Estas linhas permitem explicar uma decisão concreta, mas não demonstram que um
algoritmo seja melhor: os PID são diferentes e os contadores apresentados são
apenas destas execuções. A comparação agregada de várias repetições, com a mesma
carga e os mesmos parâmetros, é apresentada abaixo.

### Resultados experimentais

Foram realizadas cinco repetições de cada configuração, num total de 40
execuções. Todas usaram quatro aplicações em simultâneo (`core-a.csv`,
`core-b.csv`, `core-c.csv` e `memory.csv`), dois cores, 8 páginas virtuais, 3
frames físicas e `threshold=1`. Na comparação dos escalonadores manteve-se
`VM_LRU`; na comparação dos algoritmos VM manteve-se `RR`. Todas as aplicações
terminaram nas 40 execuções.

O tempo médio das aplicações é a média dos quatro valores `Elapsed` de cada
execução; a tabela apresenta a média e o desvio-padrão amostral dessas cinco
médias. O máximo médio é a média, entre repetições, do `Elapsed` da aplicação
mais demorada em cada execução. Estes tempos incluem espera na fila e
concorrência entre aplicações, não apenas tempo de CPU.

#### Escalonadores (`VM_LRU` fixo)

| Escalonador | `Elapsed` médio das aplicações (s), média ± desvio-padrão | Máximo médio (s) | Faltas VM médias (em 10 acessos) |
|---|---:|---:|---:|
| FIFO | 2,256 ± 0,131 | 3,184 | 10 |
| RR | 2,282 ± 0,003 | 3,045 | 10 |
| MLFQ | 2,245 ± 0,032 | 3,021 | 10 |

As contagens de memória foram iguais nas três configurações: 10 faltas, 2
`swap-in` e 2 `swap-out` por execução. Nesta carga, `MLFQ` teve as menores
médias de duração e de máximo, mas a diferença é pequena; a dispersão observada
em `FIFO` foi maior, incluindo uma repetição com média inferior às restantes.
Cinco repetições não permitem concluir que um escalonador seja geralmente mais
rápido, e os tempos dependem da execução concorrente e do sistema anfitrião.

#### Algoritmos VM (`RR` fixo)

Cada execução teve 10 acessos à memória. As faltas e operações de swap são
médias das cinco repetições; os tempos seguem a definição acima.

| Algoritmo VM | Faltas médias (taxa) | `swap-in` médio | `swap-out` médio | `Elapsed` médio das aplicações (s), média ± desvio-padrão | Máximo médio (s) |
|---|---:|---:|---:|---:|---:|
| FIFO | 10 (100%) | 2,0 | 2,0 | 2,286 ± 0,004 | 3,048 |
| RANDOM | 8,2 (82%) | 1,6 | 2,4 | 2,259 ± 0,057 | 3,045 |
| LRU | 10 (100%) | 2,0 | 2,0 | 2,238 ± 0,075 | 3,055 |
| NRU | 9 (90%) | 1,0 | 1,0 | 2,293 ± 0,021 | 3,056 |
| CLOCK | 10 (100%) | 2,0 | 2,0 | 2,261 ± 0,056 | 3,047 |

Nesta sequência, `RANDOM` teve menos faltas em média, mas mais `swap-out` do
que os restantes algoritmos; `NRU` teve 9 faltas e menos operações de swap.
`FIFO`, `LRU` e `CLOCK` registaram os mesmos totais. Os tempos médios das
aplicações ficaram próximos e a variabilidade entre repetições foi comparável
ou superior às diferenças entre médias; não se pode inferir uma vantagem geral
de desempenho. Os resultados de `RANDOM` variam com as vítimas escolhidas e
cinco repetições constituem uma amostra limitada.

## Cenários e execução

`run.sh` inicia o simulador e uma aplicação por cada opção `--scen`; os perfis
são executados simultaneamente. Exemplos:

```sh
./run.sh --vpages 8 --pframes 3 --threshold 1 --vm FIFO --scen scenarios/memory.csv
./run.sh --vpages 8 --pframes 3 --threshold 1 --vm LRU --scen scenarios/memory.csv
./run.sh --cores 2 --sched RR --scen scenarios/core-a.csv --scen scenarios/core-b.csv --scen scenarios/core-c.csv
./run.sh --cores 2 --sched MLFQ --scen scenarios/core-a.csv --scen scenarios/core-b.csv --scen scenarios/core-c.csv
```

`memory.csv` exerce leituras, escritas, evicções e swap com oito páginas virtuais
e três frames físicas. `core-a.csv`, `core-b.csv` e `core-c.csv` usam bursts
longos, bloqueios e valores de `nice` distintos; com dois cores permitem observar
workers independentes, preempções e prioridades MLFQ. Os logs identificam o core
que despacha/preempta cada processo e a página escolhida para evicção.

## Validação realizada

- Compilação com `cmake --build cmake-build-debug -j2`.
- 40 execuções de medição: cinco repetições por cada escalonador e algoritmo VM,
  com quatro aplicações concorrentes; todas terminaram e os dados foram
  agregados na secção de resultados experimentais.
- Execução de `memory.csv` com FIFO, RANDOM, LRU, NRU e CLOCK.
- Execução concorrente de três aplicações com RR e MLFQ em dois cores, e de duas
  aplicações com FIFO num core.
- Verificação de `--help` e rejeição de `--cores 0`.