#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static long cpu_used_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <vm_id> <burst_ms>\n", argv[0]);
        return EXIT_FAILURE;
    }
    int id = atoi(argv[1]);
    long burst = atol(argv[2]);
    if (burst <= 0)
        return EXIT_FAILURE;

    printf("    [vm%d] booted as pid %d, needs %ld ms of CPU\n", id, (int)getpid(), burst);
    fflush(stdout);

    volatile unsigned long work = 0;
    int next_mark = 25;
    long used = cpu_used_ms();
    while (used < burst) {
        for (unsigned long i = 0; i < 200000UL; i++)
            work += i;
        used = cpu_used_ms();
        int percent = (int)(used * 100 / burst);
        while (next_mark < 100 && percent >= next_mark) {
            printf("    [vm%d] %d%% done\n", id, next_mark);
            fflush(stdout);
            next_mark += 25;
        }
    }

    printf("    [vm%d] finished\n", id);
    fflush(stdout);
    return EXIT_SUCCESS;
}
