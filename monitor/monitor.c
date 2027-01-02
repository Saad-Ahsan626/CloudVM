#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include "cloudvm.h"
#include "utils.h"

static volatile sig_atomic_t quit = 0;

static void on_sigint(int sig)
{
    (void)sig;
    quit = 1;
}

int main(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    const struct shm_table *t = NULL;
    while (!quit) {
        if (!t)
            t = shm_attach_readonly();
        if (t && !manager_alive(t)) {
            shmdt(t);
            t = NULL;
        }
        printf("\033[H\033[J");
        printf("CloudVM Monitor   (refreshes every second, Ctrl+C to quit)\n\n");
        if (t) {
            printf("Manager pid: %d   Uptime: %ld s\n", (int)t->manager_pid,
                   (now_ms() - t->start_ms) / 1000);
            print_table(t);
            printf("\n");
            print_memory(t);
        } else {
            printf("Waiting for the manager to start (./bin/manager)...\n");
        }
        fflush(stdout);
        sleep_ms(1000);
    }
    if (t)
        shmdt(t);
    printf("\n");
    return 0;
}
