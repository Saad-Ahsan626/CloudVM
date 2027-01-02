#ifndef PROCESS_H
#define PROCESS_H

#include "cloudvm.h"

void install_sigchld_handler(void);
int vm_spawn(struct vm *v);
void vm_reap_all(void);
int vm_stop(int id);
int vm_snapshot(int id);
void vm_kill_all(void);

#endif
