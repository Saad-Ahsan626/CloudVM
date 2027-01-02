#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "manager.h"
#include "allocator.h"
#include "buffer.h"
#include "diskio.h"
#include "ipc.h"
#include "logger.h"
#include "menu.h"
#include "paging.h"
#include "process.h"
#include "scheduler.h"
#include "utils.h"

struct shm_table *g_table = NULL;
pthread_mutex_t table_lock = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t res_lock = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t res_cond = PTHREAD_COND_INITIALIZER;
volatile sig_atomic_t g_running = 1;
volatile sig_atomic_t g_child_exited = 0;

struct vm *find_vm_by_id(int id)
{
    if (id < 1 || id > g_table->count)
        return NULL;
    return &g_table->vms[id - 1];
}

struct vm *find_vm_by_pid(pid_t pid)
{
    for (int i = 0; i < g_table->count; i++)
        if (g_table->vms[i].pid == pid)
            return &g_table->vms[i];
    return NULL;
}

static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s [--policy fcfs|rr|priority] [--quantum MS]\n", prog);
    exit(EXIT_FAILURE);
}

static void start_thread(pthread_t *t, void *(*fn)(void *), const char *name)
{
    int rc = pthread_create(t, NULL, fn, NULL);
    if (rc != 0) {
        errno = rc;
        die(name);
    }
}

static int another_manager(void)
{
    pid_t other = ipc_running_manager();
    if (other <= 0)
        return 0;
    fprintf(stderr, "Manager is already running (pid %d). Stop it with ./bin/vmctl shutdown.\n",
            (int)other);
    return 1;
}

static void print_summary(void)
{
    int done = 0;
    long total_wait = 0;
    long total_tat = 0;
    for (int i = 0; i < g_table->count; i++) {
        const struct vm *v = &g_table->vms[i];
        if (v->state != VM_DONE)
            continue;
        done++;
        total_wait += v->waiting_ms;
        total_tat += v->turnaround_ms;
    }
    printf("\n================ CloudVM summary ================\n");
    print_table(g_table);
    printf("\n");
    print_memory(g_table);
    printf("\nCompleted VMs: %d", done);
    if (done > 0)
        printf("   Average waiting: %.1f ms   Average turnaround: %.1f ms",
               (double)total_wait / done, (double)total_tat / done);
    printf("\n");
    if (done > 0)
        log_event("SUMMARY policy=%s completed=%d avg_waiting=%.1fms avg_turnaround=%.1fms",
                  policy_name(g_table->policy), done,
                  (double)total_wait / done, (double)total_tat / done);
}

int main(int argc, char **argv)
{
    int policy = -1;
    int quantum_ms = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--policy") == 0 && i + 1 < argc) {
            policy = policy_from_name(argv[++i]);
            if (policy < 0)
                usage(argv[0]);
        } else if (strcmp(argv[i], "--quantum") == 0 && i + 1 < argc) {
            quantum_ms = atoi(argv[++i]);
            if (quantum_ms < TICK_MS)
                usage(argv[0]);
        } else {
            usage(argv[0]);
        }
    }

    if (access(WORKER_PATH, X_OK) != 0) {
        fprintf(stderr, "Cannot run %s. Build with 'make' and start the manager from the project folder.\n",
                WORKER_PATH);
        return EXIT_FAILURE;
    }

    if (another_manager())
        return EXIT_FAILURE;
    if (policy < 0 && menu_available()) {
        if (menu_choose_policy(&policy, &quantum_ms) < 0 || another_manager())
            return EXIT_FAILURE;
    }
    if (policy < 0)
        policy = POLICY_RR;
    if (quantum_ms == 0)
        quantum_ms = RR_QUANTUM_MS;
    if (ipc_create() < 0)
        die("ipc_create");
    g_table->active = 1;
    g_table->manager_pid = getpid();
    g_table->policy = policy;
    g_table->quantum_ms = quantum_ms;
    g_table->free_cpus = HOST_CPUS;
    g_table->free_ram = HOST_RAM_MB;
    g_table->free_disk = HOST_DISK_MB;
    g_table->start_ms = now_ms();

    if (disk_start() < 0) {
        perror("Cannot open " RECORD_PATH);
        ipc_destroy();
        return EXIT_FAILURE;
    }
    if (logger_start() < 0) {
        perror("Cannot open " LOG_PATH);
        ipc_destroy();
        return EXIT_FAILURE;
    }
    signal(SIGPIPE, SIG_IGN);
    install_sigchld_handler();

    sigset_t stop_set;
    sigemptyset(&stop_set);
    sigaddset(&stop_set, SIGINT);
    sigaddset(&stop_set, SIGTERM);
    sigaddset(&stop_set, SIGHUP);
    pthread_sigmask(SIG_BLOCK, &stop_set, NULL);

    buf_init();
    scheduler_config(policy, quantum_ms);

    pthread_t req_tid;
    pthread_t ctl_tid;
    pthread_t alloc_tid;
    pthread_t admit_tid;
    pthread_t sched_tid;
    pthread_t page_tid;
    pthread_t menu_tid;
    log_event("MANAGER started pid=%d policy=%s quantum=%dms host=%d CPU / %dMB / %dMB disk",
              (int)getpid(), policy_name(policy), quantum_ms, HOST_CPUS, HOST_RAM_MB, HOST_DISK_MB);
    int use_menu = menu_available();
    if (use_menu)
        logger_hide();
    else
        printf("Send requests with ./bin/vmctl, watch with ./bin/monitor, press Ctrl+C to stop.\n");

    start_thread(&req_tid, request_thread, "request thread");
    start_thread(&ctl_tid, control_thread, "control thread");
    start_thread(&alloc_tid, allocator_thread, "allocator thread");
    start_thread(&admit_tid, admit_thread, "admit thread");
    start_thread(&sched_tid, scheduler_thread, "scheduler thread");
    start_thread(&page_tid, paging_thread, "paging thread");
    if (use_menu)
        start_thread(&menu_tid, menu_thread, "menu thread");

    int sig = 0;
    sigwait(&stop_set, &sig);
    const char *reason = "shutdown request";
    if (sig == SIGINT)
        reason = "Ctrl+C";
    else if (sig == SIGHUP)
        reason = "terminal closed";
    log_event("MANAGER shutting down (%s)", reason);

    g_running = 0;
    ipc_close_queue();
    buf_close();
    pthread_mutex_lock(&res_lock);
    pthread_cond_broadcast(&res_cond);
    pthread_mutex_unlock(&res_lock);

    pthread_join(req_tid, NULL);
    pthread_join(ctl_tid, NULL);
    pthread_join(alloc_tid, NULL);
    pthread_join(admit_tid, NULL);
    pthread_join(sched_tid, NULL);
    pthread_join(page_tid, NULL);
    if (use_menu)
        pthread_join(menu_tid, NULL);

    vm_kill_all();
    print_summary();
    logger_stop();
    buf_destroy();
    ipc_destroy();
    return EXIT_SUCCESS;
}
