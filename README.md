# OSSIM — Simulador de Paginação de Memória

Sistemas Operativos 2026/2027 — Universidade Lusófona.

Simulador de um sistema operativo simplificado. Dois programas comunicam por
*socket* UNIX:

- **`application`** — processo de utilizador. Lê um perfil de *bursts* (tempo de
  CPU, E/S e páginas acedidas) de um ficheiro `.csv` e envia pedidos `RUN` /
  `BLOCK` ao simulador.
- **`ossim`** — o "SO": servidor de *sockets*, filas de processos, escalonador e
  gestão de memória virtual com paginação e *swap*.

O enunciado está em **[`enunciado.md`](enunciado.md)** e o formato dos ficheiros
`.csv` em **[`FORMATO_CSV.md`](FORMATO_CSV.md)**.

## Páginas e frames

- **Página (virtual)** — bloco de memória do ponto de vista do processo. O espaço
  de endereços de cada processo é dividido em páginas numeradas de `0` a `N-1`.
  São os números que aparecem nos `.csv`. O argumento `--vpages` define quantas
  páginas tem cada processo.
- **Frame (física)** — bloco da RAM real, do mesmo tamanho que uma página. O
  argumento `--pframes` define quantas frames a RAM simulada tem.

Uma página só pode ser usada se estiver numa frame. A tabela de páginas de cada
processo guarda em que frame está cada página. Se não estiver em nenhuma, dá-se
uma **falta de página** (*page fault*): a página é trazida do *swap* (disco) ou
alocada pela primeira vez. Quando já não há frames livres, o **algoritmo de
substituição** (`--vm`) escolhe uma frame ocupada e expulsa a página que lá está.
Se essa página estiver **suja** (foi escrita), é gravada em *swap* (*swap-out*);
se estiver limpa, é simplesmente descartada. Trazer uma página de volta do disco
é um *swap-in*.

Normalmente há mais páginas do que frames (por omissão, 16 páginas para 10
frames). É por isso que é preciso substituir páginas: se `--pframes` fosse igual ou
maior que `--vpages`, nunca haveria substituições.

No `.csv`, uma página não negativa (`3`) é uma **leitura** e uma negativa (`-3`) é uma
**escrita** na página 3 (fica suja). A página `0` também é válida.

## Compilar e correr no CLion com o Docker DOLOS

O código compila e corre dentro do contentor **DOLOS** (Linux), ao qual o CLion se
liga por SSH (por omissão `aluno@localhost`, porta `2222`).

### 1. Configurar o CLion (uma vez)

1. Ter o contentor DOLOS a correr.
2. **Settings → Build, Execution, Deployment → Toolchains**: acrescentar uma
   *toolchain* **Remote Host** (SSH) para o DOLOS e escolhê-la como predefinida.
3. **Settings → Build, Execution, Deployment → Deployment**, selecionar o servidor
   SFTP do DOLOS:
   - separador **Connection** → *Root path*: `/home/aluno` (botão *Autodetect*);
   - separador **Mappings** → *Deployment path*: `trabalho3`, ou seja
     `/home/aluno/trabalho3`.
4. **Settings → Build, Execution, Deployment → CMake**, no perfil que usa a
   *toolchain* remota, pôr *Build directory* = `build` (caminho **relativo**, não
   absoluto nem em `/tmp`).

Resultado: fontes em `/home/aluno/trabalho3` e binários em
`/home/aluno/trabalho3/build`.

### 2. Compilar

**É preciso compilar os dois programas, `ossim` e `application`, antes de
executar.** São dois alvos separados: se compilar só um, o outro não existe em
`build/` e a execução falha. No CLion, fazer *Build* de cada alvo (selecionar o
alvo na lista de configurações e *Build*) ou usar *Build → Build All*. Ou, num
terminal do DOLOS (por exemplo `ssh -p 2222 aluno@localhost`), o comando abaixo
compila ambos:

```sh
cd /home/aluno/trabalho3
cmake -S . -B build && cmake --build build
```

### 3. Executar (precisa de dois terminais no DOLOS)

Confirme que `build/ossim` e `build/application` existem (passo 2). O simulador
tem de estar a correr **antes** da aplicação.

**Terminal 1** — o simulador:

```sh
cd /home/aluno/trabalho3
./build/ossim --cores 2 --sched RR --vm LRU
```

**Terminal 2** — a aplicação (uma por perfil `.csv`):

```sh
cd /home/aluno/trabalho3
./build/application scenarios/core-a.csv
```

Para várias aplicações em simultâneo, lance cada uma em segundo plano (`&`) e
espere por todas:

```sh
./build/application scenarios/core-a.csv &
./build/application scenarios/core-b.csv &
wait
```

Para correr o simulador e as aplicações de uma só vez, com logs, use o `run.sh`
(ver abaixo).

(No CLion pode abrir dois terminais em *Terminal* → *+*, ou criar duas
configurações de execução, `ossim` e `application`, esta última com o
`scenarios/core-a.csv` como argumento.)

`Ctrl-C` no terminal 1 termina o simulador. Cada `application` imprime `Elapsed`,
`CPU` e `BLOCKED` (segundos) quando termina; após parar os workers, o `ossim`
imprime uma única linha agregada com as estatísticas de memória.

## Argumentos do `ossim`

| Argumento | Valor por omissão | Significado |
|---|---|---|
| `--vpages N` | `16` | Nº de páginas virtuais de cada processo (≥ 1). As páginas dos `.csv` têm de estar entre 0 e `N-1`. |
| `--pframes N` | `10` | Nº de frames físicas da RAM simulada (≥ 1). |
| `--cores N` | `1` | Número de threads `core_worker` / cores de CPU simulados (≥ 1). |
| `--threshold N` | `3` | Nº mínimo de frames livres a manter (≥ 0). Quando o nº de frames livres desce abaixo de `N`, antes do pedido seguinte começa a substituição de páginas e continua até voltar a haver `N` livres. |
| `--vm ALGO` | `FIFO` | Algoritmo de substituição: `FIFO`, `RANDOM`, `LRU`, `NRU` ou `CLOCK`. |
| `--sched ALGO` | `FIFO` | Escalonador: `FIFO`, `RR` (fatia de 500 ms) ou `MLFQ` (três níveis e fatias crescentes). |
| `--help` | — | Mostra a utilização e termina. |

Exemplos:

```sh
./build/ossim                                          # tudo por omissão
./build/ossim --cores 2 --sched RR --vm NRU
./build/ossim --vpages 8 --pframes 3 --threshold 1 --vm CLOCK
```

`--threshold 0` continua a garantir uma frame disponível para cada acesso; deixa de
manter frames de reserva adicionais.
No `MLFQ`, `nice <= -5` começa no nível de maior prioridade, `nice >= 5` no nível
mais baixo e os restantes valores no nível intermédio; um burst de CPU esgotado
rebaixa o processo e a conclusão de E/S promove-o um nível.

### Script `run.sh`: correr tudo de uma vez

O `run.sh` arranca o `ossim`, corre a(s) `application`, termina o simulador no fim e
guarda o output em ficheiros de log (na pasta atual):

- `ossim-<data-hora>.log` — output do simulador (inclui a linha `stats`);
- `basic-<data-hora>.log` — output da(s) aplicação(ões).

Qualquer argumento do `ossim` (ver a tabela abaixo) pode ser passado ao script; cada
`--scen` indica o `.csv` de uma aplicação (pode repetir). Sem argumentos (ou com
`--help`) mostra a ajuda.

```sh
./run.sh                                                                  # mostra a ajuda
./run.sh --vpages 8 --pframes 3 --threshold 1 --vm LRU --scen scenarios/memory.csv
./run.sh --cores 2 --sched RR --scen scenarios/core-a.csv --scen scenarios/core-b.csv --scen scenarios/core-c.csv
./run.sh --cores 2 --sched MLFQ --scen scenarios/core-a.csv --scen scenarios/core-b.csv --scen scenarios/core-c.csv
```

Procura os binários em `build/` e depois em `cmake-build-debug/`; para usar outra
pasta, `BUILD_DIR=minha-pasta ./run.sh ...`. Os dois programas têm de estar
compilados (ver acima). No fim, o script mostra a linha `stats` no terminal.

### Cenários fornecidos

| Ficheiro | Argumentos | Descrição |
|---|---|---|
| `scenarios/basico.csv` | valores por omissão | Perfil base fornecido. |
| `scenarios/memory.csv` | `--vpages 8 --pframes 3 --threshold 1` | Leituras/escritas para observar evicção e swap. |
| `scenarios/core-a.csv`, `core-b.csv`, `core-c.csv` | `--cores 2 --sched RR` ou `MLFQ` | Bursts longos, prioridades `nice` distintas e bloqueios; executar em simultâneo. |

Pode criar os seus próprios (ver `FORMATO_CSV.md`).

Com `--cores 2` aparecem workers independentes `[Core 0]`, `[Core 1]`; os logs
`[VM ALGO]` mostram cada decisão de evicção. O escalonador protege as filas e o estado
de memória com um mutex, e `ready_cond` acorda cores que aguardam trabalho. O worker
de comandos trata ligações/pedidos e o worker de bloqueios termina as operações de E/S.

## Entrega

Gerar o `entrega.zip` (fontes, `CMakeLists.txt`, scripts e cenários) e submeter esse
ficheiro no Moodle, juntamente com o relatório:

```sh
cmake -S . -B build
cmake --build build --target archive     # cria build/entrega.zip
```

O zip fica na pasta de *build* (`build/entrega.zip`, ou `cmake-build-debug/entrega.zip`
se for essa a pasta que o CLion usa). Como o comando corre no DOLOS, o ficheiro fica
lá, não no seu computador. Para o trazer para o seu computador, a partir de um
terminal local:

```sh
scp -P 2222 aluno@localhost:trabalho3/build/entrega.zip .
```

Também pode descarregá-lo pelo CLion: **Tools → Deployment → Browse Remote Host**,
abrir `trabalho2/build`, botão direito em `entrega.zip` → *Download to...*.

Confira o conteúdo antes de submeter: `unzip -l entrega.zip`.

## Protocolo `application` ⇄ `ossim`

```
Simulador                           Aplicações
   |                                    |
   | <---- App1 RUN (tempo, páginas) -- |
   | ----- App1 ACK (relógio) --------> |
   | <---- App2 RUN (tempo, páginas) -- |
   | ----- App2 ACK (relógio) --------> |
   | ----- App1 DONE (relógio) -------> |
   | <---- App1 BLOCK (tempo) --------- |
   | ----- App1 ACK (relógio) --------> |
   | ----- App2 DONE (relógio) -------> |
   | <---- App2 BLOCK (tempo) --------- |
   | ----- App2 ACK (relógio) --------> |
```

A mensagem `RUN` transporta a lista de páginas virtuais acedidas no *burst*
(ver `FORMATO_CSV.md`).
