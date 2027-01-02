#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/shm.h>
#include <unistd.h>
#include "manager.h"
#include "ipc.h"
#include "buffer.h"
#include "diskio.h"
#include "logger.h"
#include "paging.h"
#include "process.h"
#include "utils.h"

static int msq_id = -1;
static int shm_id = -1;

static int is_manager_process(pid_t pid)
{
    char path[64];
    char name[32] = "";
    snprintf(path, sizeof(path), "/proc/%d/comm", (int)pid);
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    if (!fgets(name, sizeof(name), f))
        name[0] = '\0';
    fclose(f);
    return strcmp(name, "manager\n") == 0;
}

pid_t ipc_running_manager(void)
{
    int id = shmget(SHM_KEY, sizeof(struct shm_table), 0);
    if (id < 0)
        return 0;
    struct shm_table *old = shmat(id, NULL, 0);
    if (old == (void *)-1)
        return 0;
    pid_t pid = 0;
    if (old->active && is_manager_process(old->manager_pid))
        pid = old->manager_pid;
    else
        old->active = 0;
    shmdt(old);
    return pid;
}

int ipc_create(void)
{
    int old = msgget(MSG_KEY, 0);
    if (old >= 0)
        msgctl(old, IPC_RMID, NULL);
    msq_id = msgget(MSG_KEY, IPC_CREAT | IPC_EXCL | 0666);
    if (msq_id < 0)
        return -1;

    old = shmget(SHM_KEY, 0, 0);
    if (old >= 0)
        shmctl(old, IPC_RMID, NULL);
    shm_id = shmget(SHM_KEY, sizeof(struct shm_table), IPC_CREAT | IPC_EXCL | 0666);
    if (shm_id < 0)
        return -1;
    void *p = shmat(shm_id, NULL, 0);
    if (p == (void *)-1)
        return -1;
    g_table = p;
    memset(g_table, 0, sizeof(*g_table));
    return 0;
}

void ipc_close_queue(void)
{
    if (msq_id >= 0) {
        msgctl(msq_id, IPC_RMID, NULL);
        msq_id = -1;
    }
}

void ipc_destroy(void)
{
    ipc_close_queue();
    if (g_table) {
        g_table->active = 0;
        shmdt(g_table);
        g_table = NULL;
    }
    if (shm_id >= 0) {
        shmctl(shm_id, IPC_RMID, NULL);
        shm_id = -1;
    }
}

static void handle_create(struct vm_request *req)
{
    if (req->vcpus < 1 || req->vcpus > HOST_CPUS || req->ram_mb < 1 ||
        req->ram_mb > HOST_RAM_MB || req->disk_mb < 1 || req->disk_mb > HOST_DISK_MB ||
        req->burst_ms < 1) {
        log_event("REJECT request: cpu=%d ram=%dMB disk=%dMB burst=%dms is outside host limits",
                  req->vcpus, req->ram_mb, req->disk_mb, req->burst_ms);
        return;
    }
    pthread_mutex_lock(&table_lock);
    if (g_table->count >= MAX_VMS) {
        pthread_mutex_unlock(&table_lock);
        log_event("REJECT request: VM table is full (%d VMs)", MAX_VMS);
        return;
    }
    struct vm *v = &g_table->vms[g_table->count];
    memset(v, 0, sizeof(*v));
    v->id = g_table->count + 1;
    v->vcpus = req->vcpus;
    v->ram_mb = req->ram_mb;
    v->disk_mb = req->disk_mb;
    v->priority = req->priority;
    v->burst_ms = req->burst_ms;
    v->remaining_ms = req->burst_ms;
    v->state = VM_WAITING;
    v->arrival_ms = now_ms();
    paging_init_vm(v);
    record_save(v);
    g_table->count++;
    req->vm_id = v->id;
    pthread_mutex_unlock(&table_lock);

    log_event("REQUEST vm%d cpu=%d ram=%dMB disk=%dMB burst=%dms prio=%d",
              req->vm_id, req->vcpus, req->ram_mb, req->disk_mb, req->burst_ms, req->priority);
    buf_put(req);
}

static int receive(struct vm_request *req, long type)
{
    while (msgrcv(msq_id, req, REQ_SIZE, type, 0) < 0) {
        if (errno != EINTR)
            return -1;
    }
    return 0;
}

void *request_thread(void *arg)
{
    (void)arg;
    struct vm_request req;
    while (g_running && receive(&req, MSG_TYPE_CREATE) == 0) {
        if (g_running && req.op == OP_CREATE)
            handle_create(&req);
    }
    return NULL;
}

void *control_thread(void *arg)
{
    (void)arg;
    struct vm_request req;
    while (g_running && receive(&req, MSG_TYPE_CONTROL) == 0) {
        if (!g_running)
            break;
        switch (req.op) {
        case OP_STOP:
            if (vm_stop(req.vm_id) < 0)
                log_event("STOP vm%d ignored: no such active VM", req.vm_id);
            break;
        case OP_SNAPSHOT:
            vm_snapshot(req.vm_id);
            break;
        case OP_SHUTDOWN:
            log_event("SHUTDOWN requested by vmctl");
            kill(getpid(), SIGTERM);
            break;
        default:
            log_event("Unknown request op=%d", req.op);
            break;
        }
    }
    return NULL;
}
