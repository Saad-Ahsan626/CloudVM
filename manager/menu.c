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

static void print_current_table(void)
{
    static struct shm_table copy;
    pthread_mutex_lock(&table_lock);
    pthread_mutex_lock(&res_lock);
    copy = *g_table;
    pthread_mutex_unlock(&res_lock);
    pthread_mutex_unlock(&table_lock);
    print_table(&copy);
}

static int show_table(void)
{
    char line[64];
    struct pollfd input;
    input.fd = STDIN_FILENO;
    input.events = POLLIN;
    while (g_running) {
        printf("\033[H\033[J");
        print_current_table();
        printf("\nPress Enter to go back to the menu\n");
        fflush(stdout);
        if (poll(&input, 1, REFRESH_MS) > 0)
            return read_line(line, sizeof(line));
    }
    return -1;
}

void *menu_thread(void *arg)
{
    (void)arg;
    while (g_running) {
        printf("\nManager Menu\n");
        printf("1. Show VM table\n");
        printf("2. Stop a VM\n");
        printf("3. Shutdown\n\n");
        int choice = read_number("Enter choice", 1, 3);
        if (choice < 0)
            break;
        printf("\n");
        if (choice == 1) {
            if (show_table() < 0)
                break;
        } else if (choice == 2) {
            int id = read_number("VM id", 1, MAX_VMS);
            if (id < 0)
                break;
            if (vm_stop(id) < 0)
                printf("vm%d is not active\n", id);
            else
                printf("Stopping vm%d\n", id);
        } else {
            kill(getpid(), SIGTERM);
            break;
        }
    }
    return NULL;
}
