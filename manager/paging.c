#include "manager.h"
#include "diskio.h"
#include "logger.h"
#include "pages.h"
#include "paging.h"
#include "utils.h"

#define PAGING_MS 100
#define REFS_PER_TICK 5
#define MAX_JOBS (MAX_RUNNING * REFS_PER_TICK)

struct page_job {
    int vm_id;
    int page;
    int evicted;
};

static struct page_memory fifo_memory[MAX_VMS];
static struct page_memory lru_memory[MAX_VMS];
static struct page_source sources[MAX_VMS];

void paging_init_vm(struct vm *v)
{
    int i = v->id - 1;
    v->frames = frames_for_ram(v->ram_mb);
    memory_init(&fifo_memory[i], v->frames);
    memory_init(&lru_memory[i], v->frames);
    sources[i].seed = (unsigned int)v->id;
    sources[i].base = 0;
}

static int use_page(struct vm *v, struct page_job *job)
{
    int i = v->id - 1;
    int evicted;
    int page = next_page(&sources[i]);

    v->page_refs++;
    if (page_access(&fifo_memory[i], PAGE_FIFO, page, &evicted))
        v->fifo_faults++;
    if (!page_access(&lru_memory[i], PAGE_LRU, page, &evicted))
        return 0;

    v->lru_faults++;
    v->disk_reads++;
    if (evicted >= 0)
        v->disk_writes++;
    job->vm_id = v->id;
    job->page = page;
    job->evicted = evicted;
    return 1;
}

static int run_pages(struct page_job *jobs)
{
    int count = 0;
    int vms = 0;
    pthread_mutex_lock(&table_lock);
    for (int i = 0; i < g_table->count && vms < MAX_RUNNING; i++) {
        struct vm *v = &g_table->vms[i];
        if (v->state != VM_RUNNING || v->stop_requested)
            continue;
        vms++;
        for (int r = 0; r < REFS_PER_TICK; r++)
            count += use_page(v, &jobs[count]);
    }
    pthread_mutex_unlock(&table_lock);
    return count;
}

void *paging_thread(void *arg)
{
    (void)arg;
    struct page_job jobs[MAX_JOBS];
    while (g_running) {
        sleep_ms(PAGING_MS);
        int count = run_pages(jobs);
        for (int i = 0; i < count; i++)
            if (disk_swap(jobs[i].vm_id, jobs[i].evicted, jobs[i].page) < 0)
                log_event("DISK error on vm%d block %d", jobs[i].vm_id, jobs[i].page);
    }
    return NULL;
}
