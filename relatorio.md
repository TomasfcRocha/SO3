# Trabalho Prático 3 — Simulador concorrente

## Identificação

- **Autor:** Tomás Filipe Corrente Rocha a22509631
- **Repositório GitHub:** preencher com o URL do repositório do trabalho.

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
- Execução de `memory.csv` com FIFO, RANDOM, LRU, NRU e CLOCK.
- Execução concorrente de três aplicações com RR e MLFQ em dois cores, e de duas
  aplicações com FIFO num core.
- Verificação de `--help` e rejeição de `--cores 0`.