#ifndef PAGING_H
#define PAGING_H

#include "cloudvm.h"

void paging_init_vm(struct vm *v);
void *paging_thread(void *arg);

#endif
