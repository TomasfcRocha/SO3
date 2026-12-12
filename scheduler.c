#include "scheduler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "msg.h"

static const char *SCHED_NAMES[] = { "FIFO", "RR", "MLFQ", NULL };
static sched_algo_en sched_algo = SCHED_ALGO_FIFO;

int set_sched_algo(const char *name) {
    for (int i = 0; SCHED_NAMES[i] != NULL; i++) {
        if (strcasecmp(SCHED_NAMES[i], name) == 0) {
            sched_algo = (sched_algo_en) i;
            return sched_algo;
        }
    }
    return -1;
}

const char *get_sched_algo_str(void) {
    return SCHED_NAMES[sched_algo];
}

/** Send DONE to the application and move the finished burst to the command queue. */
void finish_burst(uint32_t current_time_ms, queue_t *cq, pcb_t *task) {
    msg_t msg = {
        .pid = task->pid,
        .request = PROCESS_REQUEST_DONE,
        .time_ms = current_time_ms
    };
    if (write(task->sockfd, &msg, sizeof(msg_t)) != sizeof(msg_t)) {
        perror("write");
    }
    enqueue_pcb(cq, task);
}

static pcb_t *dequeue_ready(queue_t *rq) {
    if (sched_algo != SCHED_ALGO_MLFQ) return dequeue_pcb(rq);

    queue_elem_t *best = NULL;
    for (queue_elem_t *elem = rq->head; elem; elem = elem->next) {
        if (!best || elem->pcb->mlfq_level < best->pcb->mlfq_level) best = elem;
    }
    if (!best) return NULL;

    queue_elem_t *removed = remove_queue_elem(rq, best);
    if (!removed) return NULL;
    pcb_t *task = removed->pcb;
    free(removed);
    return task;
}

static uint32_t quantum_for(const pcb_t *task) {
    if (sched_algo == SCHED_ALGO_RR) return TIME_SLICE_MS;
    uint32_t level = (uint32_t)task->mlfq_level;
    if (level >= MLFQ_LEVELS) level = MLFQ_LEVELS - 1;
    return (TIME_SLICE_MS / 2) << level;
}

static void dispatch(queue_t *rq, pcb_t **cpu_task, uint32_t current_time_ms, int core_id) {
    *cpu_task = dequeue_ready(rq);
    if (!*cpu_task) return;

    (*cpu_task)->slice_start_ms = current_time_ms;
    (*cpu_task)->quantum_elapsed_ms = 0;
    (*cpu_task)->status = TASK_RUNNING;
    printf("[Core %d] Dispatch PID %d (level=%d, sched=%s) at %u ms\n",
           core_id, (*cpu_task)->pid, (*cpu_task)->mlfq_level,
           get_sched_algo_str(), current_time_ms);
}

int scheduler(uint32_t current_time_ms, queue_t *rq, queue_t *cq, pcb_t **cpu_task, int core_id) {
    int placed = 0;

    if (*cpu_task) {
        pcb_t *task = *cpu_task;
        uint32_t remaining = task->time_ms > task->ellapsed_time_ms
                           ? task->time_ms - task->ellapsed_time_ms : 0;
        uint32_t tick = remaining < TICKS_MS ? remaining : TICKS_MS;
        task->ellapsed_time_ms += tick;
        task->quantum_elapsed_ms += tick;

        if (task->ellapsed_time_ms >= task->time_ms) {
            printf("[Core %d] Burst complete for PID %d at %u ms\n", core_id, task->pid, current_time_ms);
            finish_burst(current_time_ms, cq, task);
            task->status = TASK_STOPPED;
            *cpu_task = NULL;
        } else if (sched_algo != SCHED_ALGO_FIFO && task->quantum_elapsed_ms >= quantum_for(task)) {
            if (sched_algo == SCHED_ALGO_MLFQ && task->mlfq_level < MLFQ_LEVELS - 1) {
                task->mlfq_level++;
            }
            printf("[Core %d] Preempt PID %d (level=%d) at %u ms\n",
                   core_id, task->pid, task->mlfq_level, current_time_ms);
            task->status = TASK_RUNNING;
            task->quantum_elapsed_ms = 0;
            if (enqueue_pcb(rq, task)) {
                *cpu_task = NULL;
            } else {
                fprintf(stderr, "Failed to requeue PID %d after quantum\n", task->pid);
            }
        }
    }

    if (!*cpu_task && rq->size > 0) {
        dispatch(rq, cpu_task, current_time_ms, core_id);
        placed = *cpu_task != NULL;
    }
    return placed;
}

void scheduler_promote(pcb_t *task) {
    if (sched_algo == SCHED_ALGO_MLFQ && task && task->mlfq_level > 0) {
        task->mlfq_level--;
        printf("[MLFQ] Promote PID %d to level %d after I/O\n", task->pid, task->mlfq_level);
    }
}
