#ifndef IPC_H
#define IPC_H

int ipc_create(void);
void ipc_close_queue(void);
void ipc_destroy(void);
void *request_thread(void *arg);

#endif
