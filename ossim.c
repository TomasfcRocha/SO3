#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

#include "scheduler.h"
#include "virtmem.h"
#include "msg.h"
#include "queue.h"

static volatile sig_atomic_t shutdown_requested = 0;
static atomic_bool workers_running = ATOMIC_VAR_INIT(1);
static pthread_mutex_t state_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready_cond = PTHREAD_COND_INITIALIZER;

void handle_signal(int sig) {
    (void)sig;
    shutdown_requested = 1;
}

int parse_uint_arg(const char *name, const char *val, int min, int *out) {
    char *endptr;
    errno = 0;
    long v = strtol(val, &endptr, 10);
    if (errno != 0 || *endptr != '\0' || v < min || v > INT_MAX) {
        fprintf(stderr, "Error: invalid number for %s: %s\n", name, val);
        return -1;
    }
    *out = (int)v;
    return 0;
}

int parse_args(int argc, char *argv[], int *vpages, int *pframes, int *threshold, int *cores) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--vpages") == 0) {
            if (i + 1 >= argc || parse_uint_arg("--vpages", argv[++i], 1, vpages) < 0) return -1;
        } else if (strcmp(argv[i], "--pframes") == 0) {
            if (i + 1 >= argc || parse_uint_arg("--pframes", argv[++i], 1, pframes) < 0) return -1;
        } else if (strcmp(argv[i], "--threshold") == 0) {
            if (i + 1 >= argc || parse_uint_arg("--threshold", argv[++i], 0, threshold) < 0) return -1;
        } else if (strcmp(argv[i], "--cores") == 0) {
            if (i + 1 >= argc || parse_uint_arg("--cores", argv[++i], 1, cores) < 0) return -1;
        } else if (strcmp(argv[i], "--vm") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "Error: --vm requires a name [FIFO, RANDOM, LRU, NRU, CLOCK]\n");
                return -1;
            }
            if (set_eviction_algo(argv[++i]) < 0) {          // B12
                fprintf(stderr, "Error: invalid / unimplemented eviction algo: %s\n", argv[i]);
                return -1;
            }
        } else if (strcmp(argv[i], "--sched") == 0) {
            if (i + 1 >= argc || set_sched_algo(argv[++i]) < 0) {
                fprintf(stderr, "Error: --sched requires FIFO, RR or MLFQ\n");
                return -1;
            }
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [--sched FIFO|RR|MLFQ] [--cores N] [--vpages N] [--pframes N] "
                   "[--threshold N] [--vm FIFO|RANDOM|LRU|NRU|CLOCK]\n", argv[0]);
            return 1;
        } else {
            fprintf(stderr, "Unknown option: %s\nTry --help\n", argv[i]);
            return -1;
        }
    }
    return 0;
}

/**
 * Serve the page list of the burst that was just placed on the CPU: for each
 * virtual page, evict if needed and then request it. A negative page id means a
 * write (dirty).
 */
void handle_pages(pcb_t *task, frame_table_t *frame_table, swap_hash_t *swap,
                         int threshold) {
    for (uint32_t i = 0; i < task->requested_pages.count; i++) {
        int vpn = task->requested_pages.ids[i];
        int is_write = 0;
        if (vpn == INT_MIN) {
            fprintf(stderr, "Ignoring invalid page number for PID %d\n", task->pid);
            continue;
        }
        if (vpn < 0) { is_write = 1; vpn = -vpn; }

        pte_t *existing_pte = find_page(&task->page_table, vpn);
        if (!existing_pte) {
            fprintf(stderr, "Invalid virtual page %d for PID %d\n", vpn, task->pid);
            continue;
        }
        if (!is_active(existing_pte)) page_eviction(frame_table, swap, threshold);
        pte_t *pte = page_request(task, frame_table, swap, vpn);
        if (!pte) continue;
        pte->present = 1;
        pte->referenced = 1;
        pte->last_accessed = now_ms();
        if (is_write) pte->dirty = 1;
    }
}

typedef struct {
    queue_t *command_queue;
    queue_t *ready_queue;
    queue_t *blocked_queue;
    int server_fd;
    frame_table_t *frame_table;
    swap_hash_t *swap;
    int threshold;
    int num_vpages;
} simulator_t;

typedef struct {
    simulator_t *simulator;
    int core_id;
} core_worker_arg_t;

static void sleep_tick(void) {
    struct timespec delay = { .tv_sec = 0, .tv_nsec = TICKS_MS * 1000000L };
    nanosleep(&delay, NULL);
}

static void *command_worker(void *arg) {
    simulator_t *sim = arg;
    while (atomic_load(&workers_running)) {
        pthread_mutex_lock(&state_lock);
        check_new_commands(sim->command_queue, sim->blocked_queue, sim->ready_queue,
                           sim->server_fd, now_ms(), sim->frame_table, sim->swap, sim->num_vpages);
        if (sim->ready_queue->size > 0) pthread_cond_broadcast(&ready_cond);
        pthread_mutex_unlock(&state_lock);
        sleep_tick();
    }
    return NULL;
}

static void *block_worker(void *arg) {
    simulator_t *sim = arg;
    while (atomic_load(&workers_running)) {
        pthread_mutex_lock(&state_lock);
        check_blocked_queue(sim->blocked_queue, sim->command_queue, now_ms());
        pthread_mutex_unlock(&state_lock);
        sleep_tick();
    }
    return NULL;
}

static void *core_worker(void *arg) {
    core_worker_arg_t *worker = arg;
    simulator_t *sim = worker->simulator;
    pcb_t *cpu_task = NULL;

    while (atomic_load(&workers_running)) {
        pthread_mutex_lock(&state_lock);
        while (atomic_load(&workers_running) && !cpu_task && sim->ready_queue->size == 0) {
            pthread_cond_wait(&ready_cond, &state_lock);
        }
        if (!atomic_load(&workers_running)) {
            pthread_mutex_unlock(&state_lock);
            break;
        }

        int placed = 0;
        if (!cpu_task) {
            placed = scheduler(now_ms(), sim->ready_queue, sim->command_queue,
                               &cpu_task, worker->core_id);
        }
        if (placed && cpu_task) handle_pages(cpu_task, sim->frame_table, sim->swap, sim->threshold);
        pthread_mutex_unlock(&state_lock);

        if (!cpu_task) continue;
        sleep_tick();

        pthread_mutex_lock(&state_lock);
        if (atomic_load(&workers_running)) {
            placed = scheduler(now_ms(), sim->ready_queue, sim->command_queue,
                               &cpu_task, worker->core_id);
            if (placed && cpu_task) handle_pages(cpu_task, sim->frame_table, sim->swap, sim->threshold);
            if (sim->ready_queue->size > 0) pthread_cond_broadcast(&ready_cond);
        }
        pthread_mutex_unlock(&state_lock);
    }
    return NULL;
}

int main(int argc, char *argv[]) {
    int num_vpages = 16;
    int num_pframes = 10;
    int min_pages_threshold = 3;
    int num_cores = 1;

    int res = parse_args(argc, argv, &num_vpages, &num_pframes, &min_pages_threshold, &num_cores);
    if (res > 0) return EXIT_SUCCESS;
    if (res < 0) return EXIT_FAILURE;

    sigset_t signal_set;
    sigemptyset(&signal_set);
    sigaddset(&signal_set, SIGINT);
    sigaddset(&signal_set, SIGTERM);
    int sigmask_error = pthread_sigmask(SIG_BLOCK, &signal_set, NULL);
    if (sigmask_error != 0) {
        fprintf(stderr, "Failed to block signals: %s\n", strerror(sigmask_error));
        return EXIT_FAILURE;
    }

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    printf("OSSIM: scheduler=%s, eviction=%s, cores=%d, vpages=%d, pframes=%d, threshold=%d\n",
           get_sched_algo_str(), get_eviction_algo_str(), num_cores,
           num_vpages, num_pframes, min_pages_threshold);

    queue_t command_queue = {0};
    queue_t ready_queue   = {0};
    queue_t blocked_queue = {0};

    frame_table_t *frame_table = create_frame_table(num_pframes);
    if (frame_table == NULL) {                       // B14
        fprintf(stderr, "Failed to create frame table\n");
        return EXIT_FAILURE;
    }
    swap_hash_t swap = {0};

    int server_fd = setup_server_socket(SOCKET_PATH);
    if (server_fd < 0) {
        fprintf(stderr, "Failed to set up server socket\n");
        return EXIT_FAILURE;
    }
    printf("Scheduler server listening on %s...\n", SOCKET_PATH);
    reset_time();

    simulator_t simulator = {
        .command_queue = &command_queue,
        .ready_queue = &ready_queue,
        .blocked_queue = &blocked_queue,
        .server_fd = server_fd,
        .frame_table = frame_table,
        .swap = &swap,
        .threshold = min_pages_threshold,
        .num_vpages = num_vpages
    };
    pthread_t command_thread, blocked_thread;
    pthread_t *core_threads = calloc((size_t)num_cores, sizeof(pthread_t));
    core_worker_arg_t *core_args = calloc((size_t)num_cores, sizeof(core_worker_arg_t));
    if (!core_threads || !core_args) {
        fprintf(stderr, "Failed to allocate worker thread data\n");
        free(core_threads);
        free(core_args);
        close(server_fd);
        unlink(SOCKET_PATH);
        destroy_swap(&swap);
        return EXIT_FAILURE;
    }

    int command_started = 0, blocked_started = 0, cores_started = 0;
    if (pthread_create(&command_thread, NULL, command_worker, &simulator) != 0) {
        fprintf(stderr, "Failed to create command_worker\n");
        goto stop_workers;
    }
    command_started = 1;
    if (pthread_create(&blocked_thread, NULL, block_worker, &simulator) != 0) {
        fprintf(stderr, "Failed to create block_worker\n");
        goto stop_workers;
    }
    blocked_started = 1;
    for (int i = 0; i < num_cores; i++) {
        core_args[i].simulator = &simulator;
        core_args[i].core_id = i;
        if (pthread_create(&core_threads[i], NULL, core_worker, &core_args[i]) != 0) {
            fprintf(stderr, "Failed to create core_worker %d\n", i);
            goto stop_workers;
        }
        cores_started++;
    }

    pthread_sigmask(SIG_UNBLOCK, &signal_set, NULL);
    while (!shutdown_requested) sleep_tick();

stop_workers:
    pthread_sigmask(SIG_UNBLOCK, &signal_set, NULL);
    atomic_store(&workers_running, 0);
    pthread_mutex_lock(&state_lock);
    pthread_cond_broadcast(&ready_cond);
    pthread_mutex_unlock(&state_lock);
    for (int i = 0; i < cores_started; i++) pthread_join(core_threads[i], NULL);
    if (blocked_started) pthread_join(blocked_thread, NULL);
    if (command_started) pthread_join(command_thread, NULL);
    print_vm_stats();
    free(core_args);
    free(core_threads);

    printf("[Scheduler] Cleaning up and shutting down...\n");
    close(server_fd);
    unlink(SOCKET_PATH);
    destroy_swap(&swap);
    free(frame_table->free_stack.ids);
    free(frame_table->eviction_order.ids);
    free(frame_table->frames);
    free(frame_table);
    printf("[Scheduler] Shutdown complete.\n");
    return 0;
}
