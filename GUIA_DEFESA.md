# Guia de comandos para a defesa

Este guia reúne comandos para compilar e demonstrar o simulador. Executa-os a
partir da pasta principal do projeto. Para a demonstração ao vivo, usa dois
terminais: o simulador tem de arrancar antes das aplicações.

## Preparação

Compila os dois programas, se ainda não estiverem atualizados:

```sh
cmake --build cmake-build-debug --target ossim application
```

Para consultar as opções disponíveis:

```sh
./cmake-build-debug/ossim --help
./run.sh --help
```

## Demonstração ao vivo em dois terminais

O exemplo abaixo usa dois cores, `RR` e `LRU`, com poucas frames para tornar
visíveis as faltas e substituições de páginas.

Abre **duas janelas de terminal independentes**. Em ambientes GNOME, podes
abrir ambas a partir de um terminal já aberto executando este comando duas
vezes (ou executar as duas linhas):

```sh
gnome-terminal --working-directory=/home/tomas/Downloads/SO2026-T2-codigo-base
gnome-terminal --working-directory=/home/tomas/Downloads/SO2026-T2-codigo-base
```

Em muitos ambientes Linux, `Ctrl+Alt+T` também abre uma janela; repete o atalho
para abrir a segunda. Não uses o botão `Go` para executar o guião inteiro: isso
corre os comandos na mesma consola e não separa o simulador das aplicações. Se
abriste os terminais sem definir a pasta de trabalho, executa em cada janela:

```sh
cd /home/tomas/Downloads/SO2026-T2-codigo-base
```

**Terminal 1 — inicia o simulador e deixa-o a correr:**

```sh
./cmake-build-debug/ossim --cores 2 --sched RR --vm LRU --vpages 8 --pframes 3 --threshold 1
```

Quando o simulador estiver à espera de pedidos, vai à **segunda janela** e
lança as quatro aplicações em simultâneo:

```sh
./cmake-build-debug/application scenarios/core-a.csv &
./cmake-build-debug/application scenarios/core-b.csv &
./cmake-build-debug/application scenarios/core-c.csv &
./cmake-build-debug/application scenarios/memory.csv &
wait
```

Espera que o `wait` termine; depois, volta à primeira janela e carrega `Ctrl+C`
para o simulador terminar os workers e apresentar as estatísticas agregadas.
Não interrompas o simulador antes de as aplicações acabarem.

## Demonstração automática com `run.sh`

O script arranca o simulador e as aplicações, termina o simulador quando elas
acabam e guarda os resultados em logs na pasta atual. É prático para ensaiar;
ao contrário da execução manual em dois terminais, não mostra em direto toda a
saída do simulador.

```sh
BUILD_DIR=cmake-build-debug ./run.sh \
  --cores 2 --sched RR --vm LRU --vpages 8 --pframes 3 --threshold 1 \
  --scen scenarios/core-a.csv \
  --scen scenarios/core-b.csv \
  --scen scenarios/core-c.csv \
  --scen scenarios/memory.csv
```

O script indica os nomes dos ficheiros `ossim-<data-hora>.log` e
`basic-<data-hora>.log` criados. O log do simulador inclui a linha `stats`.

## Comparar algoritmos

Mantém os cenários e os parâmetros iguais e muda apenas o algoritmo que estás a
demonstrar. Para comparar escalonadores, repete o comando com `--sched FIFO`,
`--sched RR` e `--sched MLFQ`. Para comparar substituição de páginas, mantém o
escalonador e repete com `--vm FIFO`, `--vm RANDOM`, `--vm LRU`, `--vm NRU` e
`--vm CLOCK`.

Exemplo de comando para repetir, alterando uma opção de cada vez:

```sh
BUILD_DIR=cmake-build-debug ./run.sh \
  --cores 2 --sched MLFQ --vm CLOCK --vpages 8 --pframes 3 --threshold 1 \
  --scen scenarios/core-a.csv \
  --scen scenarios/core-b.csv \
  --scen scenarios/core-c.csv \
  --scen scenarios/memory.csv
```

`RANDOM` pode escolher vítimas diferentes em execuções distintas. Nos cenários
`core-a.csv`, `core-b.csv` e `core-c.csv`, os valores `nice` e os bloqueios
ajudam a discutir prioridades e concorrência, sobretudo em `MLFQ`. O cenário
`memory.csv`, com 8 páginas virtuais e 3 frames físicas, é o mais indicado para
observar faltas, evicções e, quando há páginas escritas, operações de swap. O
`scenarios/basico.csv` é uma alternativa simples para explicar o fluxo geral.

## O que apontar durante a execução

- As mensagens `[Core 0]` e `[Core 1]` mostram trabalho executado pelos workers
  dos dois cores.
- As mensagens de escalonamento mostram que processo foi despachado ou voltou
  a competir por CPU; relaciona-as com os bursts e bloqueios dos CSV.
- As mensagens `[VM ALGO]` ajudam a explicar a vítima escolhida quando é
  necessário substituir uma página. Uma escrita pode deixar a página suja e
  levar a uma operação de swap.
- As aplicações imprimem os tempos `Elapsed`, `CPU` e `BLOCKED` no fim; o
  simulador apresenta as estatísticas agregadas quando é interrompido.

Ao comparar resultados, explica que alteraste apenas o escalonador ou apenas o
algoritmo VM, mantendo o resto da carga constante. Assim, fica mais claro a que
se deve a diferença observada.

## Guião oral para a defesa

### Apresentação inicial

> O objetivo deste trabalho foi estender o simulador para suportar vários cores
> e execução concorrente. O `ossim.c` cria um `command_worker`, um
> `block_worker` e um `core_worker` por cada core indicado por `--cores`. O
> worker de comandos recebe pedidos das aplicações e coloca trabalho nas filas;
> o worker de bloqueios trata o fim dos períodos de E/S; e cada worker de core
> executa os bursts que lhe são atribuídos. O escalonador está em
> `scheduler.c`, e a substituição de páginas em `virtmem.c`.
>
> O estado partilhado é protegido por um mutex. Quando não há trabalho, os
> cores esperam numa variável de condição, em vez de consultarem continuamente
> a fila. Durante o tempo simulado de CPU, o core liberta o mutex para permitir
> que os outros workers avancem. Implementei FIFO, RR e MLFQ para escalonamento,
> e FIFO, RANDOM, LRU, NRU e CLOCK para substituição de páginas. Vou demonstrar
> a execução com várias aplicações, apontar decisões concretas nos logs e
> relacioná-las com os resultados medidos.

### Explicação durante a demonstração

Ao arrancar a demonstração, podes dizer:

> Estou a usar duas cores e quatro aplicações concorrentes. Os cenários
> `core-a.csv`, `core-b.csv` e `core-c.csv` permitem acompanhar bursts,
> prioridades iniciais e bloqueios; `memory.csv`, com oito páginas virtuais e
> três frames, provoca faltas e substituições de páginas. Vou começar com RR e
> LRU e manter os cenários e os parâmetros iguais quando comparar algoritmos.

Aponta apenas alguns eventos relevantes nos logs:

- **Dois cores:** as linhas `[Core 0]` e `[Core 1]` mostram os workers a receber
  trabalho. No exemplo registado no relatório, ambos despacham processos aos
  `115 ms`; o core 0 volta a escalonar aos `625 ms`, cerca de 510 ms depois,
  compatível com a fatia de 500 ms de RR e a granularidade dos ticks.
- **Escalonamento:** FIFO atende os bursts prontos por ordem de chegada; RR
  devolve à fila um burst que não terminou ao esgotar a fatia; MLFQ usa fatias
  de 250, 500 e 1000 ms, desce o nível quando a fatia se esgota e promove um
  nível após E/S. Nesta implementação, MLFQ escolhe a prioridade no despacho,
  sem interromper imediatamente um processo em execução quando chega outro de
  prioridade superior.
- **Memória:** uma linha `[VM ALGO] Evict` identifica a vítima. `dirty=1`
  significa que a página foi alterada e pode exigir `swap-out`; os contadores
  finais mostram faltas, `swap-in` e `swap-out`. RANDOM pode escolher vítimas
  diferentes entre execuções.
- **Concorrência:** explica que os workers podem progredir independentemente,
  mas as alterações ao estado partilhado são protegidas. A variável de
  condição permite aos cores dormir quando a fila está vazia; ao acordar,
  voltam a verificar se há trabalho.

### Como apresentar os resultados

> Fiz cinco repetições por configuração, num total de 40 execuções: 15 para os
> três escalonadores e 25 para os cinco algoritmos VM. Usei quatro aplicações,
> dois cores, oito páginas virtuais e três frames. Ao comparar escalonadores,
> mantive LRU; ao comparar algoritmos VM, mantive RR. Os tempos incluem espera
> na fila e concorrência, não apenas tempo de CPU.

Na comparação dos escalonadores, o `Elapsed` médio foi 2,256 s para FIFO,
2,282 s para RR e 2,245 s para MLFQ. Nesta carga, MLFQ teve a menor média, mas
a diferença é pequena e cinco repetições não permitem generalizar. Na
comparação VM, RANDOM teve em média 8,2 faltas em 10 acessos; NRU teve 9 e
menos operações médias de swap (1 `swap-in` e 1 `swap-out`). FIFO, LRU e CLOCK
tiveram 10 faltas e 2 operações médias de cada tipo. Os tempos ficaram
próximos; estes resultados descrevem apenas os cenários e parâmetros testados,
não provam que um algoritmo seja sempre melhor.

Se mostrares o exemplo concreto dos logs no relatório, explica que a linha
`[VM LRU] Evict ... dirty=1` regista a expulsão de uma página alterada e que
`swap-out=2` resume as escritas em swap dessa execução. Os PID e tempos são
específicos daquela execução e podem variar.

### Perguntas prováveis

- **O que protege o mutex?** As estruturas partilhadas, como filas e estado
  dos processos/memória, para evitar atualizações simultâneas inconsistentes.
- **Porque usar uma variável de condição?** Para os cores esperarem sem fazer
  *busy waiting* quando não há trabalho; depois do sinal, verificam novamente
  a condição da fila.
- **Porque um único mutex global?** Simplifica a proteção de operações que
  podem atualizar várias estruturas relacionadas; em contrapartida, serializa
  as secções críticas e pode limitar o paralelismo enquanto está adquirido.
- **Os resultados provam que MLFQ ou RANDOM são melhores?** Não. São médias de
  cinco repetições numa carga específica; servem para descrever o que aconteceu
  nesse ensaio, não para estabelecer uma conclusão universal.
- **O que significa `Elapsed`?** É o tempo decorrido comunicado pela aplicação
  e inclui espera e concorrência, não apenas execução de CPU.
- **Como termina o simulador?** Depois de as aplicações concluírem, envia-se
  `Ctrl+C`; o simulador pede o encerramento, acorda workers à espera, junta as
  threads e apresenta as estatísticas.

Não é necessário explicar todas as linhas. Escolhe um despacho, um bloqueio ou
preempção e uma evicção, prevê o que deveria acontecer e mostra como o log
confirma essa decisão.