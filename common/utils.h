#ifndef UTILS_H
#define UTILS_H

#include "cloudvm.h"

long now_ms(void);
void sleep_ms(long ms);
void die(const char *msg);
const struct shm_table *shm_attach_readonly(void);
const char *state_name(int state);
const char *policy_name(int policy);
int policy_from_name(const char *name);
void print_table(const struct shm_table *t);

#endif
