#ifndef CLOUDVM_H
#define CLOUDVM_H

#include <sys/types.h>

#define HOST_CPUS 4
#define HOST_RAM_MB 2048
#define HOST_DISK_MB 1024
#define MAX_VMS 64
#define MAX_RUNNING 2
#define BUF_SIZE 8
#define RR_QUANTUM_MS 500
#define TICK_MS 100
#define MIN_PRIORITY 0
#define MAX_PRIORITY 9

#define MSG_KEY 0x434c5631
#define SHM_KEY 0x434c5632
#define MSG_TYPE_CREATE 1
#define MSG_TYPE_CONTROL 2
#define DATA_DIR "data"
#define RECORD_PATH "data/records.dat"
#define LOG_DIR "logs"
#define LOG_PATH "logs/cloudvm.log"
#define WORKER_PATH "bin/vm_worker"
#define BENCH_PATH "bin/bench"

enum vm_state {
    VM_WAITING,
    VM_READY,
    VM_RUNNING,
    VM_PAUSED,
    VM_DONE,
    VM_STOPPED
};

enum sched_policy {
    POLICY_FCFS,
    POLICY_RR,
    POLICY_PRIORITY
};

enum request_op {
    OP_CREATE = 1,
    OP_STOP,
    OP_SNAPSHOT,
    OP_SHUTDOWN
};

struct vm {
    int id;
    pid_t pid;
    int vcpus;
    int ram_mb;
    int disk_mb;
    int priority;
    int burst_ms;
    int remaining_ms;
    int run_ms;
    int slice_ms;
    int state;
    int stop_requested;
    int frames;
    int page_refs;
    int fifo_faults;
    int lru_faults;
    int disk_reads;
    int disk_writes;
    long seq;
    long arrival_ms;
    long start_ms;
    long finish_ms;
    long waiting_ms;
    long turnaround_ms;
};

struct vm_request {
    long mtype;
    int op;
    int vm_id;
    int vcpus;
    int ram_mb;
    int disk_mb;
    int priority;
    int burst_ms;
};

#define REQ_SIZE (sizeof(struct vm_request) - sizeof(long))

struct vm_record {
    int id;
    int state;
    int vcpus;
    int ram_mb;
    int disk_mb;
    int priority;
    int burst_ms;
    int fifo_faults;
    int lru_faults;
    long waiting_ms;
    long turnaround_ms;
};

struct shm_table {
    int active;
    pid_t manager_pid;
    int policy;
    int quantum_ms;
    int count;
    int free_cpus;
    int free_ram;
    int free_disk;
    int running;
    long start_ms;
    struct vm vms[MAX_VMS];
};

#endif
