#include <stdio.h>
#include <string.h>
#include "cloudvm.h"
#include "pages.h"

#define JOBS 8
#define RANDOM_REFS 2000

struct job {
    int arrival;
    int burst;
    int priority;
    int left;
    int slice;
    int running;
    int finish;
    long seq;
};

static const int arrivals[JOBS] = {0, 0, 200, 400, 600, 800, 1000, 1200};
static const int bursts[JOBS] = {6000, 4000, 1000, 3000, 500, 2000, 5000, 1500};
static const int priorities[JOBS] = {5, 3, 4, 1, 2, 0, 7, 6};

static int can_start(const struct job *j, int now)
{
    return j->left > 0 && !j->running && j->arrival <= now;
}

static int comes_before(const struct job *a, const struct job *b, int policy)
{
    if (policy == POLICY_PRIORITY && a->priority != b->priority)
        return a->priority < b->priority;
    return a->seq < b->seq;
}

static void run_policy(int policy, const char *name)
{
    struct job jobs[JOBS];
    long seq = JOBS;
    int done = 0;
    int pauses = 0;
    memset(jobs, 0, sizeof(jobs));
    for (int i = 0; i < JOBS; i++) {
        jobs[i].arrival = arrivals[i];
        jobs[i].burst = bursts[i];
        jobs[i].left = bursts[i];
        jobs[i].priority = priorities[i];
        jobs[i].seq = i;
    }

    for (int now = 0; done < JOBS; now += TICK_MS) {
        int running = 0;
        int ready = 0;
        for (int i = 0; i < JOBS; i++) {
            running += jobs[i].running;
            if (!can_start(&jobs[i], now))
                continue;
            ready++;
            if (jobs[i].left == jobs[i].burst && jobs[i].seq < JOBS)
                jobs[i].seq = seq++;
        }

        int needed = ready - (MAX_RUNNING - running);
        for (int i = 0; i < JOBS && policy == POLICY_RR && needed > 0; i++) {
            if (jobs[i].running && jobs[i].slice >= RR_QUANTUM_MS) {
                jobs[i].running = 0;
                jobs[i].seq = seq++;
                running--;
                needed--;
                pauses++;
            }
        }

        while (running < MAX_RUNNING) {
            struct job *best = NULL;
            for (int i = 0; i < JOBS; i++)
                if (can_start(&jobs[i], now) && (!best || comes_before(&jobs[i], best, policy)))
                    best = &jobs[i];
            if (!best)
                break;
            best->running = 1;
            best->slice = 0;
            running++;
        }

        for (int i = 0; i < JOBS; i++) {
            if (!jobs[i].running)
                continue;
            jobs[i].left -= TICK_MS;
            jobs[i].slice += TICK_MS;
            if (jobs[i].left <= 0) {
                jobs[i].running = 0;
                jobs[i].finish = now + TICK_MS;
                done++;
            }
        }
    }

    double waiting = 0;
    double turnaround = 0;
    for (int i = 0; i < JOBS; i++) {
        turnaround += jobs[i].finish - jobs[i].arrival;
        waiting += jobs[i].finish - jobs[i].arrival - jobs[i].burst;
    }
    printf("%-12s %-15.1f %-18.1f %d\n", name, waiting / JOBS, turnaround / JOBS, pauses);
}

static int count_faults(const int *refs, int count, int frames, int policy)
{
    struct page_memory m;
    int evicted;
    int faults = 0;
    memory_init(&m, frames);
    for (int i = 0; i < count; i++)
        faults += page_access(&m, policy, refs[i], &evicted);
    return faults;
}

static void compare(const char *title, const int *refs, int count, int from, int to)
{
    printf("\n%s (%d page requests)\n", title, count);
    printf("%-8s %-14s %-14s\n", "FRAMES", "FIFO FAULTS", "LRU FAULTS");
    for (int frames = from; frames <= to; frames++)
        printf("%-8d %-14d %-14d\n", frames,
               count_faults(refs, count, frames, PAGE_FIFO),
               count_faults(refs, count, frames, PAGE_LRU));
}

int main(void)
{
    static const int book[] = {7, 0, 1, 2, 0, 3, 0, 4, 2, 3, 0, 3, 2, 1, 2, 0, 1, 7, 0, 1};
    static const int belady[] = {1, 2, 3, 4, 1, 2, 5, 1, 2, 3, 4, 5};
    static int random_refs[RANDOM_REFS];
    struct page_source source = {1, 0};

    printf("CPU scheduling: %d simulated VMs, %d run at once\n\n", JOBS, MAX_RUNNING);
    printf("%-12s %-15s %-18s %s\n", "POLICY", "AVG WAIT (ms)", "AVG TURNAROUND", "PAUSES");
    run_policy(POLICY_FCFS, "FCFS");
    run_policy(POLICY_RR, "Round Robin");
    run_policy(POLICY_PRIORITY, "Priority");

    printf("\nPage replacement: FIFO and LRU\n");
    compare("Textbook example", book, sizeof(book) / sizeof(book[0]), 3, 4);
    compare("Belady's anomaly", belady, sizeof(belady) / sizeof(belady[0]), 3, 4);
    for (int i = 0; i < RANDOM_REFS; i++)
        random_refs[i] = next_page(&source);
    compare("VM-like requests", random_refs, RANDOM_REFS, MIN_FRAMES, MAX_FRAMES);
    return 0;
}
