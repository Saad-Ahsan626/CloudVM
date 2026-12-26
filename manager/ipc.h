#ifndef IPC_H
#define IPC_H

pid_t ipc_running_manager(void);
int ipc_create(void);
void ipc_close_queue(void);
void ipc_destroy(void);
void *request_thread(void *arg);
void *control_thread(void *arg);

#endif
