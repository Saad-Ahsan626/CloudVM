#ifndef MANAGER_H
#define MANAGER_H

#include <pthread.h>
#include <signal.h>
#include "cloudvm.h"

extern struct shm_table *g_table;
extern pthread_mutex_t table_lock;
extern pthread_mutex_t res_lock;
extern pthread_cond_t res_cond;
extern volatile sig_atomic_t g_running;
extern volatile sig_atomic_t g_child_exited;
extern long g_seq;

struct vm *find_vm_by_id(int id);
struct vm *find_vm_by_pid(pid_t pid);

#endif
