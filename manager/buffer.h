#ifndef BUFFER_H
#define BUFFER_H

#include "cloudvm.h"

void buf_init(void);
int buf_put(const struct vm_request *req);
int buf_get(struct vm_request *req);
void buf_close(void);
void buf_destroy(void);

#endif
