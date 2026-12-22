#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/ipc.h>
#include <sys/shm.h>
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
    printf("   Running: %d/%d   Free CPUs: %d/%d   Free RAM: %d/%d MB\n\n",
           t->running, MAX_RUNNING, t->free_cpus, HOST_CPUS, t->free_ram, HOST_RAM_MB);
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
