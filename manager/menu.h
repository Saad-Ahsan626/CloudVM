#ifndef MENU_H
#define MENU_H

int menu_available(void);
int menu_choose_policy(int *policy, int *quantum_ms);
void *menu_thread(void *arg);

#endif
