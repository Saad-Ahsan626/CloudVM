#ifndef DISKIO_H
#define DISKIO_H

#include "cloudvm.h"

int disk_start(void);
int disk_create(int vm_id, int disk_mb);
int disk_swap(int vm_id, int page_out, int page_in);
int disk_snapshot(int vm_id);
void disk_delete(int vm_id);
void record_save(const struct vm *v);

#endif
