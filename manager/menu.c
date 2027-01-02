#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "manager.h"
#include "menu.h"
#include "process.h"
#include "utils.h"

#define REFRESH_MS 500
#define LOG_LINES 15
#define MAX_QUANTUM_MS 5000

int menu_available(void)
{
    return isatty(STDIN_FILENO) && tcgetpgrp(STDIN_FILENO) == getpgrp();
}

static int read_line(char *line, int size)
{
    struct pollfd input;
    input.fd = STDIN_FILENO;
    input.events = POLLIN;
    while (g_running) {
        if (poll(&input, 1, 200) <= 0)
            continue;
        int n = read(STDIN_FILENO, line, size - 1);
        if (n == 0 && isatty(STDIN_FILENO)) {
            printf("\n");
            n = 1;
            line[0] = '\n';
        }
        if (n <= 0)
            return -1;
        line[n] = '\0';
        return 0;
    }
    return -1;
}

static int read_number(const char *text, int min, int max)
{
    char line[64];
    while (1) {
        printf("%s (%d-%d): ", text, min, max);
        fflush(stdout);
        if (read_line(line, sizeof(line)) < 0)
            return -1;
        char *end;
        long value = strtol(line, &end, 10);
        if (end != line && *end == '\n' && value >= min && value <= max)
            return (int)value;
        printf("Wrong input, try again\n");
    }
}

int menu_choose_policy(int *policy, int *quantum_ms)
{
    printf("\nChoose scheduling policy\n");
    printf("1. FCFS\n");
    printf("2. Round Robin\n");
    printf("3. Priority\n\n");
    int choice = read_number("Enter choice", 1, 3);
    if (choice < 0)
        return -1;
    if (choice == 1)
        *policy = POLICY_FCFS;
    else if (choice == 2)
        *policy = POLICY_RR;
    else
        *policy = POLICY_PRIORITY;
    if (*policy == POLICY_RR && *quantum_ms == 0) {
        *quantum_ms = read_number("Time quantum in ms, 500 is normal", TICK_MS, MAX_QUANTUM_MS);
        if (*quantum_ms < 0)
            return -1;
    }
    printf("\n");
    return 0;
}

static struct shm_table copy;

static void copy_table(void)
{
    pthread_mutex_lock(&table_lock);
    pthread_mutex_lock(&res_lock);
    copy = *g_table;
    pthread_mutex_unlock(&res_lock);
    pthread_mutex_unlock(&table_lock);
}

static void print_current_table(void)
{
    copy_table();
    print_table(&copy);
}

static void print_current_memory(void)
{
    copy_table();
    print_memory(&copy);
}

static void print_last_logs(void)
{
    char text[4096];
    long max = sizeof(text) - 1;
    FILE *f = fopen(LOG_PATH, "r");
    if (!f) {
        printf("No logs yet\n");
        return;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    if (size > max)
        fseek(f, size - max, SEEK_SET);
    else
        fseek(f, 0, SEEK_SET);
    int start = fread(text, 1, max, f);
    fclose(f);
    text[start] = '\0';

    int lines = 0;
    while (start > 0) {
        if (text[start - 1] == '\n')
            lines++;
        if (lines > LOG_LINES)
            break;
        start--;
    }
    printf("%s", text + start);
}

static int show_until_enter(void (*print_screen)(void))
{
    char line[64];
    struct pollfd input;
    input.fd = STDIN_FILENO;
    input.events = POLLIN;
    while (g_running) {
        printf("\033[H\033[J");
        print_screen();
        printf("\nPress Enter to go back to the menu\n");
        fflush(stdout);
        if (poll(&input, 1, REFRESH_MS) > 0)
            return read_line(line, sizeof(line));
    }
    return -1;
}

static int run_benchmarks(void)
{
    char line[256];
    FILE *f = popen("./" BENCH_PATH, "r");
    if (!f) {
        printf("Cannot run %s\n", BENCH_PATH);
        return 0;
    }
    while (fgets(line, sizeof(line), f))
        printf("%s", line);
    pclose(f);
    printf("\nPress Enter to go back to the menu\n");
    fflush(stdout);
    return read_line(line, sizeof(line));
}

void *menu_thread(void *arg)
{
    (void)arg;
    while (g_running) {
        printf("\nManager Menu\n");
        printf("1. Show VM table\n");
        printf("2. Show logs\n");
        printf("3. Stop a VM\n");
        printf("4. Show memory and disk\n");
        printf("5. Snapshot a VM\n");
        printf("6. Show VM records\n");
        printf("7. Run benchmarks\n");
        printf("8. Shutdown\n\n");
        int choice = read_number("Enter choice", 1, 8);
        if (choice < 0)
            break;
        printf("\n");
        if (choice == 1) {
            if (show_until_enter(print_current_table) < 0)
                break;
        } else if (choice == 2) {
            if (show_until_enter(print_last_logs) < 0)
                break;
        } else if (choice == 3) {
            int id = read_number("VM id", 1, MAX_VMS);
            if (id < 0)
                break;
            if (vm_stop(id) < 0)
                printf("vm%d is not active\n", id);
            else
                printf("Stopping vm%d\n", id);
        } else if (choice == 4) {
            if (show_until_enter(print_current_memory) < 0)
                break;
        } else if (choice == 5) {
            int id = read_number("VM id", 1, MAX_VMS);
            if (id < 0)
                break;
            if (vm_snapshot(id) < 0)
                printf("vm%d has no disk to copy\n", id);
            else
                printf("Saved %s/vm%d_snapshot.img\n", DATA_DIR, id);
        } else if (choice == 6) {
            if (show_until_enter(print_records) < 0)
                break;
        } else if (choice == 7) {
            if (run_benchmarks() < 0)
                break;
        } else {
            kill(getpid(), SIGTERM);
            break;
        }
    }
    return NULL;
}
