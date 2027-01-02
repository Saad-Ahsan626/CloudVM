#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include "manager.h"
#include "diskio.h"
#include "process.h"
#include "logger.h"
#include "utils.h"

static void on_sigchld(int sig)
{
    (void)sig;
    g_child_exited = 1;
}

void install_sigchld_handler(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigchld;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    if (sigaction(SIGCHLD, &sa, NULL) < 0)
        die("sigaction");
}

int vm_spawn(struct vm *v)
{
    char id_arg[16];
    char burst_arg[16];
    snprintf(id_arg, sizeof(id_arg), "%d", v->id);
    snprintf(burst_arg, sizeof(burst_arg), "%d", v->burst_ms);

    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        signal(SIGPIPE, SIG_DFL);
        setpgid(0, 0);
        logger_use_for_vm();
        raise(SIGSTOP);
        execl(WORKER_PATH, "vm_worker", id_arg, burst_arg, (char *)NULL);
        _exit(127);
    }

    int status;
    while (waitpid(pid, &status, WUNTRACED) < 0) {
        if (errno != EINTR)
            return -1;
    }
    if (!WIFSTOPPED(status))
        return -1;
    v->pid = pid;
    v->state = VM_READY;
    return 0;
}

static void release_resources(const struct vm *v)
{
    pthread_mutex_lock(&res_lock);
    g_table->free_cpus += v->vcpus;
    g_table->free_ram += v->ram_mb;
    g_table->free_disk += v->disk_mb;
    pthread_cond_broadcast(&res_cond);
    pthread_mutex_unlock(&res_lock);
}

static void finish_vm(struct vm *v, int status)
{
    long now = now_ms();
    int clean = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    v->finish_ms = now;
    v->turnaround_ms = now - v->arrival_ms;
    v->waiting_ms = v->turnaround_ms - v->run_ms;
    if (v->waiting_ms < 0)
        v->waiting_ms = 0;
    if (clean && !v->stop_requested) {
        v->state = VM_DONE;
        v->remaining_ms = 0;
        log_event("EXIT vm%d pid=%d turnaround=%ldms waiting=%ldms",
                  v->id, (int)v->pid, v->turnaround_ms, v->waiting_ms);
    } else {
        v->state = VM_STOPPED;
        log_event("STOPPED vm%d pid=%d", v->id, (int)v->pid);
    }
    log_event("PAGES vm%d refs=%d frames=%d faults fifo=%d lru=%d",
              v->id, v->page_refs, v->frames, v->fifo_faults, v->lru_faults);
    record_save(v);
    disk_delete(v->id);
    release_resources(v);
}

void vm_reap_all(void)
{
    int status;
    pid_t pid;
    g_child_exited = 0;
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        pthread_mutex_lock(&table_lock);
        struct vm *v = find_vm_by_pid(pid);
        if (v && (v->state == VM_READY || v->state == VM_RUNNING || v->state == VM_PAUSED))
            finish_vm(v, status);
        pthread_mutex_unlock(&table_lock);
    }
}

int vm_stop(int id)
{
    int result = 0;
    pthread_mutex_lock(&table_lock);
    struct vm *v = find_vm_by_id(id);
    if (!v || v->state == VM_DONE || v->state == VM_STOPPED || v->stop_requested) {
        result = -1;
    } else if (v->state == VM_WAITING) {
        pthread_mutex_lock(&res_lock);
        v->stop_requested = 1;
        v->state = VM_STOPPED;
        v->finish_ms = now_ms();
        pthread_cond_broadcast(&res_cond);
        pthread_mutex_unlock(&res_lock);
        record_save(v);
        log_event("STOPPED vm%d before it was admitted", v->id);
    } else {
        pthread_mutex_lock(&res_lock);
        v->stop_requested = 1;
        pthread_mutex_unlock(&res_lock);
        kill(v->pid, SIGKILL);
        log_event("STOP vm%d pid=%d requested", v->id, (int)v->pid);
    }
    pthread_mutex_unlock(&table_lock);
    return result;
}

int vm_snapshot(int id)
{
    int result = -1;
    pthread_mutex_lock(&table_lock);
    struct vm *v = find_vm_by_id(id);
    if (v && (v->state == VM_READY || v->state == VM_RUNNING || v->state == VM_PAUSED))
        result = disk_snapshot(id);
    pthread_mutex_unlock(&table_lock);
    if (result == 0)
        log_event("SNAPSHOT vm%d saved in %s/vm%d_snapshot.img", id, DATA_DIR, id);
    else
        log_event("SNAPSHOT vm%d failed", id);
    return result;
}

void vm_kill_all(void)
{
    vm_reap_all();
    pthread_mutex_lock(&table_lock);
    for (int i = 0; i < g_table->count; i++) {
        struct vm *v = &g_table->vms[i];
        if (v->state == VM_WAITING) {
            v->state = VM_STOPPED;
            record_save(v);
            continue;
        }
        if (v->state != VM_READY && v->state != VM_RUNNING && v->state != VM_PAUSED)
            continue;
        v->stop_requested = 1;
        kill(v->pid, SIGKILL);
        int status;
        if (waitpid(v->pid, &status, 0) == v->pid)
            finish_vm(v, status);
        else
            v->state = VM_STOPPED;
    }
    g_table->running = 0;
    pthread_mutex_unlock(&table_lock);
}
