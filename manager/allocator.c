#include "manager.h"
#include "allocator.h"
#include "buffer.h"
#include "logger.h"
#include "process.h"

static int enough_resources(int vcpus, int ram_mb)
{
    return g_table->free_cpus >= vcpus && g_table->free_ram >= ram_mb;
}

static void give_back(int vcpus, int ram_mb)
{
    pthread_mutex_lock(&res_lock);
    g_table->free_cpus += vcpus;
    g_table->free_ram += ram_mb;
    pthread_cond_broadcast(&res_cond);
    pthread_mutex_unlock(&res_lock);
}

static void admit(const struct vm_request *req)
{
    pthread_mutex_lock(&table_lock);
    struct vm *v = find_vm_by_id(req->vm_id);
    if (!v || v->state != VM_WAITING || v->stop_requested) {
        pthread_mutex_unlock(&table_lock);
        return;
    }
    int vcpus = v->vcpus;
    int ram_mb = v->ram_mb;
    int id = v->id;
    pthread_mutex_unlock(&table_lock);

    pthread_mutex_lock(&res_lock);
    if (!enough_resources(vcpus, ram_mb))
        log_event("WAIT vm%d needs %d CPU / %dMB, free %d CPU / %dMB",
                  id, vcpus, ram_mb, g_table->free_cpus, g_table->free_ram);
    while (g_running && !v->stop_requested && !enough_resources(vcpus, ram_mb))
        pthread_cond_wait(&res_cond, &res_lock);
    if (!g_running || v->stop_requested) {
        pthread_mutex_unlock(&res_lock);
        return;
    }
    g_table->free_cpus -= vcpus;
    g_table->free_ram -= ram_mb;
    pthread_mutex_unlock(&res_lock);

    pthread_mutex_lock(&table_lock);
    if (v->stop_requested || v->state != VM_WAITING) {
        give_back(vcpus, ram_mb);
        pthread_mutex_unlock(&table_lock);
        return;
    }
    if (vm_spawn(v) < 0) {
        v->state = VM_STOPPED;
        give_back(vcpus, ram_mb);
        pthread_mutex_unlock(&table_lock);
        log_event("FAILED to start vm%d", id);
        return;
    }
    v->seq = ++g_seq;
    log_event("ADMIT vm%d pid=%d (free now %d CPU / %dMB)",
              id, (int)v->pid, g_table->free_cpus, g_table->free_ram);
    pthread_mutex_unlock(&table_lock);
}

void *allocator_thread(void *arg)
{
    (void)arg;
    struct vm_request req;
    while (g_running && buf_get(&req) == 0) {
        if (req.op == OP_CREATE)
            admit(&req);
    }
    return NULL;
}
