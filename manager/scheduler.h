#ifndef SCHEDULER_H
#define SCHEDULER_H

void scheduler_config(int policy, int quantum_ms);
void *scheduler_thread(void *arg);

#endif
