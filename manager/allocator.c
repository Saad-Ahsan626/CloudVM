#include "manager.h"
#include "allocator.h"
#include "buffer.h"
#include "diskio.h"
#include "logger.h"
#include "process.h"

#define MAX_SKIPS 5

struct waiting_vm {
    struct vm *vm;
    int skipped;
};

static struct waiting_vm waiting[MAX_VMS];
static int waiting_count = 0;

static int enough_resources(const struct vm *v)
{
    return g_table->free_cpus >= v->vcpus && g_table->free_ram >= v->ram_mb &&
           g_table->free_disk >= v->disk_mb;
}

static void give_back(const struct vm *v)
{
    pthread_mutex_lock(&res_lock);
    g_table->free_cpus += v->vcpus;
    g_table->free_ram += v->ram_mb;
    g_table->free_disk += v->disk_mb;
    pthread_cond_broadcast(&res_cond);
    pthread_mutex_unlock(&res_lock);
}

static int start_vm(struct vm *v)
{
    if (disk_create(v->id, v->disk_mb) < 0) {
        log_event("DISK image for vm%d could not be created", v->id);
        return -1;
    }
    if (vm_spawn(v) < 0) {
        disk_delete(v->id);
        return -1;
    }
    return 0;
}

static void remove_waiting(int index)
{
    waiting_count--;
    for (int i = index; i < waiting_count; i++)
        waiting[i] = waiting[i + 1];
}

static void remove_stopped(void)
{
    int i = 0;
    while (i < waiting_count) {
        if (waiting[i].vm->stop_requested)
            remove_waiting(i);
        else
            i++;
    }
}

static int choose_vm(void)
{
    int best = -1;
    remove_stopped();
    if (waiting_count > 0 && waiting[0].skipped >= MAX_SKIPS)
        return enough_resources(waiting[0].vm) ? 0 : -1;
    for (int i = 0; i < waiting_count; i++) {
        if (!enough_resources(waiting[i].vm))
            continue;
        if (best < 0)
            best = i;
        else if (g_table->policy == POLICY_PRIORITY &&
                 waiting[i].vm->priority < waiting[best].vm->priority)
            best = i;
    }
    return best;
}

static struct vm *wait_for_vm(void)
{
    int index = -1;
    struct vm *v = NULL;
    pthread_mutex_lock(&res_lock);
    while (g_running && (index = choose_vm()) < 0)
        pthread_cond_wait(&res_cond, &res_lock);
    if (g_running) {
        v = waiting[index].vm;
        for (int i = 0; i < index; i++)
            waiting[i].skipped++;
        remove_waiting(index);
        g_table->free_cpus -= v->vcpus;
        g_table->free_ram -= v->ram_mb;
        g_table->free_disk -= v->disk_mb;
    }
    pthread_mutex_unlock(&res_lock);
    return v;
}

static void admit(struct vm *v)
{
    pthread_mutex_lock(&table_lock);
    if (v->stop_requested || v->state != VM_WAITING) {
        give_back(v);
        pthread_mutex_unlock(&table_lock);
        return;
    }
    if (start_vm(v) < 0) {
        v->state = VM_STOPPED;
        give_back(v);
        record_save(v);
        pthread_mutex_unlock(&table_lock);
        log_event("FAILED to start vm%d", v->id);
        return;
    }
    v->seq = ++g_seq;
    log_event("ADMIT vm%d pid=%d (free now %d CPU / %dMB / %dMB disk)",
              v->id, (int)v->pid, g_table->free_cpus, g_table->free_ram, g_table->free_disk);
    pthread_mutex_unlock(&table_lock);
}

static void add_waiting(struct vm *v)
{
    pthread_mutex_lock(&res_lock);
    if (!enough_resources(v))
        log_event("WAIT vm%d needs %d CPU / %dMB / %dMB disk, free %d CPU / %dMB / %dMB disk",
                  v->id, v->vcpus, v->ram_mb, v->disk_mb,
                  g_table->free_cpus, g_table->free_ram, g_table->free_disk);
    waiting[waiting_count].vm = v;
    waiting[waiting_count].skipped = 0;
    waiting_count++;
    pthread_cond_broadcast(&res_cond);
    pthread_mutex_unlock(&res_lock);
}

void *allocator_thread(void *arg)
{
    (void)arg;
    struct vm_request req;
    while (g_running && buf_get(&req) == 0) {
        pthread_mutex_lock(&table_lock);
        struct vm *v = find_vm_by_id(req.vm_id);
        pthread_mutex_unlock(&table_lock);
        if (v)
            add_waiting(v);
    }
    return NULL;
}

void *admit_thread(void *arg)
{
    (void)arg;
    struct vm *v;
    while ((v = wait_for_vm()) != NULL)
        admit(v);
    return NULL;
}
