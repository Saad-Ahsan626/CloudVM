#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <unistd.h>
#include "utils.h"

long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

void sleep_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

const struct shm_table *shm_attach_readonly(void)
{
    int id = shmget(SHM_KEY, 0, 0);
    if (id < 0)
        return NULL;
    void *p = shmat(id, NULL, SHM_RDONLY);
    if (p == (void *)-1)
        return NULL;
    return p;
}

int manager_alive(const struct shm_table *t)
{
    return t->active && (kill(t->manager_pid, 0) == 0 || errno == EPERM);
}

int manager_running(void)
{
    const struct shm_table *t = shm_attach_readonly();
    if (!t)
        return 0;
    int alive = manager_alive(t);
    shmdt(t);
    return alive;
}

void die(const char *msg)
{
    perror(msg);
    exit(EXIT_FAILURE);
}

const char *state_name(int state)
{
    switch (state) {
    case VM_WAITING: return "WAITING";
    case VM_READY:   return "READY";
    case VM_RUNNING: return "RUNNING";
    case VM_PAUSED:  return "PAUSED";
    case VM_DONE:    return "DONE";
    case VM_STOPPED: return "STOPPED";
    default:         return "?";
    }
}

const char *policy_name(int policy)
{
    switch (policy) {
    case POLICY_FCFS:     return "FCFS";
    case POLICY_RR:       return "Round Robin";
    case POLICY_PRIORITY: return "Priority";
    default:              return "?";
    }
}

int policy_from_name(const char *name)
{
    if (strcmp(name, "fcfs") == 0)
        return POLICY_FCFS;
    if (strcmp(name, "rr") == 0)
        return POLICY_RR;
    if (strcmp(name, "priority") == 0)
        return POLICY_PRIORITY;
    return -1;
}

void print_table(const struct shm_table *t)
{
    printf("Policy: %s", policy_name(t->policy));
    if (t->policy == POLICY_RR)
        printf(" (quantum %d ms)", t->quantum_ms);
    printf("   Running: %d/%d\n", t->running, MAX_RUNNING);
    printf("Free CPUs: %d/%d   Free RAM: %d/%d MB   Free disk: %d/%d MB\n\n",
           t->free_cpus, HOST_CPUS, t->free_ram, HOST_RAM_MB, t->free_disk, HOST_DISK_MB);
    printf("%-4s %-7s %-8s %-4s %-6s %-4s %-8s %-9s %-8s %-10s\n",
           "ID", "PID", "STATE", "CPU", "RAM", "PRI", "BURST", "REMAIN", "WAIT", "TURNAROUND");
    printf("---------------------------------------------------------------------------\n");
    for (int i = 0; i < t->count; i++) {
        const struct vm *v = &t->vms[i];
        char wait[24] = "-";
        char tat[24] = "-";
        if (v->state == VM_DONE) {
            snprintf(wait, sizeof(wait), "%ld", v->waiting_ms);
            snprintf(tat, sizeof(tat), "%ld", v->turnaround_ms);
        }
        printf("%-4d %-7d %-8s %-4d %-6d %-4d %-8d %-9d %-8s %-10s\n",
               v->id, (int)v->pid, state_name(v->state), v->vcpus, v->ram_mb,
               v->priority, v->burst_ms, v->remaining_ms, wait, tat);
    }
    if (t->count == 0)
        printf("(no VMs yet)\n");
}

void print_memory(const struct shm_table *t)
{
    long refs = 0;
    long fifo = 0;
    long lru = 0;
    printf("Page faults for the same page requests under FIFO and LRU\n\n");
    printf("%-4s %-8s %-6s %-7s %-7s %-7s %-7s %-7s %-7s %-7s\n",
           "ID", "STATE", "RAM", "FRAMES", "REFS", "FIFO", "LRU", "DISK", "READS", "WRITES");
    printf("---------------------------------------------------------------------------\n");
    for (int i = 0; i < t->count; i++) {
        const struct vm *v = &t->vms[i];
        printf("%-4d %-8s %-6d %-7d %-7d %-7d %-7d %-7d %-7d %-7d\n",
               v->id, state_name(v->state), v->ram_mb, v->frames, v->page_refs,
               v->fifo_faults, v->lru_faults, v->disk_mb, v->disk_reads, v->disk_writes);
        refs += v->page_refs;
        fifo += v->fifo_faults;
        lru += v->lru_faults;
    }
    if (t->count == 0)
        printf("(no VMs yet)\n");
    if (refs > 0)
        printf("\nFault rate: FIFO %.1f%%   LRU %.1f%%\n",
               100.0 * fifo / refs, 100.0 * lru / refs);
}

void print_records(void)
{
    struct vm_record r;
    int count = 0;
    int fd = open(RECORD_PATH, O_RDONLY);
    if (fd < 0) {
        printf("No records yet\n");
        return;
    }
    printf("VM records from %s (%d bytes each)\n\n", RECORD_PATH, (int)sizeof(r));
    printf("%-4s %-8s %-4s %-6s %-6s %-4s %-7s %-6s %-6s %-7s %-10s\n",
           "ID", "STATE", "CPU", "RAM", "DISK", "PRI", "BURST", "FIFO", "LRU", "WAIT", "TURNAROUND");
    printf("------------------------------------------------------------------------------\n");
    while (read(fd, &r, sizeof(r)) == (ssize_t)sizeof(r)) {
        printf("%-4d %-8s %-4d %-6d %-6d %-4d %-7d %-6d %-6d %-7ld %-10ld\n",
               r.id, state_name(r.state), r.vcpus, r.ram_mb, r.disk_mb, r.priority,
               r.burst_ms, r.fifo_faults, r.lru_faults, r.waiting_ms, r.turnaround_ms);
        count++;
    }
    if (count == 0)
        printf("(no VMs yet)\n");
    close(fd);
}
