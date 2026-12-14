# Trabalho Prático 3 — Simulador concorrente

## Identificação

- **Autor:** Tomás Filipe Corrente Rocha a22509631
- **Repositório GitHub:** https://github.com/TomasfcRocha/SO3.git

## Lançamento das threads

O `main()` inicializa as filas e a memória e cria três tipos de threads: um
`command_worker` para receber os pedidos das aplicações, um `block_worker` para
tratar os períodos de bloqueio e um `core_worker` por cada core definido em
`--cores`. O `command_worker` encaminha os pedidos para as filas apropriadas;
cada `core_worker` retira trabalho da fila de prontos. No encerramento, o
simulador acorda os workers à espera, aguarda que terminem e liberta os recursos.

## Sincronização

As filas, o estado dos processos e as estruturas de memória são partilhados.
O mutex global `state_lock` protege o acesso a esse estado e evita alterações
simultâneas inconsistentes. É libertado durante a espera correspondente ao tempo
de CPU simulado, para que os restantes workers possam avançar.

Quando a fila de prontos está vazia, os `core_worker` esperam na variável de
condição `ready_cond`, associada ao mutex. A chegada de trabalho assinala a
condição; ao acordar, cada core volta a verificar a fila antes de retirar um
pedido. A utilização de um único mutex simplifica a proteção de operações que
alteram estruturas relacionadas; em contrapartida, serializa as secções críticas.