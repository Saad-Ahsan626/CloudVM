#include <signal.h>
#include "manager.h"
#include "diskio.h"
#include "scheduler.h"
#include "logger.h"
#include "process.h"
#include "utils.h"

long g_seq = 0;

static int sched_policy = POLICY_RR;
static int quantum = RR_QUANTUM_MS;

void scheduler_config(int policy, int quantum_ms)
{
    sched_policy = policy;
    quantum = quantum_ms;
}

static int is_ready(const struct vm *v)
{
    return (v->state == VM_READY || v->state == VM_PAUSED) && !v->stop_requested;
}

static int comes_before(const struct vm *a, const struct vm *b)
{
    if (sched_policy == POLICY_PRIORITY && a->priority != b->priority)
        return a->priority < b->priority;
    return a->seq < b->seq;
}

static void add_run_time(long delta)
{
    pthread_mutex_lock(&table_lock);
    for (int i = 0; i < g_table->count; i++) {
        struct vm *v = &g_table->vms[i];
        if (v->state != VM_RUNNING)
            continue;
        v->run_ms += (int)delta;
        v->slice_ms += (int)delta;
        int left = v->burst_ms - v->run_ms;
        v->remaining_ms = left > 0 ? left : 0;
    }
    pthread_mutex_unlock(&table_lock);
}

static int count_running(void)
{
    int running = 0;
    for (int i = 0; i < g_table->count; i++)
        if (g_table->vms[i].state == VM_RUNNING)
            running++;
    return running;
}

static int count_ready(void)
{
    int ready = 0;
    for (int i = 0; i < g_table->count; i++)
        if (is_ready(&g_table->vms[i]))
            ready++;
    return ready;
}

static int preempt_expired(int needed)
{
    int paused = 0;
    while (paused < needed) {
        struct vm *victim = NULL;
        for (int i = 0; i < g_table->count; i++) {
            struct vm *v = &g_table->vms[i];
            if (v->state != VM_RUNNING || v->stop_requested || v->slice_ms < quantum)
                continue;
            if (!victim || v->slice_ms > victim->slice_ms)
                victim = v;
        }
        if (!victim)
            break;
        if (kill(victim->pid, SIGSTOP) < 0)
            break;
        victim->state = VM_PAUSED;
        victim->slice_ms = 0;
        victim->seq = ++g_seq;
        log_event("PAUSE vm%d (quantum %d ms used)", victim->id, quantum);
        paused++;
    }
    return paused;
}

static void dispatch(int running)
{
    while (running < MAX_RUNNING) {
        struct vm *best = NULL;
        for (int i = 0; i < g_table->count; i++) {
            struct vm *v = &g_table->vms[i];
            if (is_ready(v) && (!best || comes_before(v, best)))
                best = v;
        }
        if (!best)
            break;
        if (kill(best->pid, SIGCONT) < 0) {
            best->stop_requested = 1;
            continue;
        }
        best->state = VM_RUNNING;
        best->slice_ms = 0;
        if (best->start_ms == 0) {
            best->start_ms = now_ms();
            log_event("START vm%d pid=%d prio=%d", best->id, (int)best->pid, best->priority);
            record_save(best);
        } else {
            log_event("RESUME vm%d remaining=%dms", best->id, best->remaining_ms);
        }
        running++;
    }
    g_table->running = running;
}

static void schedule_tick(void)
{
    pthread_mutex_lock(&table_lock);
    int running = count_running();
    if (sched_policy == POLICY_RR) {
        int free_slots = MAX_RUNNING - running;
        running -= preempt_expired(count_ready() - free_slots);
    }
    dispatch(running);
    pthread_mutex_unlock(&table_lock);
}

void *scheduler_thread(void *arg)
{
    (void)arg;
    long last = now_ms();
    while (g_running) {
        sleep_ms(TICK_MS);
        long now = now_ms();
        long delta = now - last;
        last = now;
        add_run_time(delta);
        if (g_child_exited)
            vm_reap_all();
        schedule_tick();
    }
    return NULL;
}
