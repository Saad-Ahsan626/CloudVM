#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "cloudvm.h"
#include "logger.h"

static int log_fd = -1;
static int hidden = 0;
static pid_t logger_pid = -1;

static void logger_child(int read_fd, FILE *f)
{
    signal(SIGINT, SIG_IGN);
    signal(SIGTERM, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    fprintf(f, "======== CloudVM manager session ========\n");
    fflush(f);
    char buf[1024];
    ssize_t n;
    while ((n = read(read_fd, buf, sizeof(buf))) != 0) {
        if (n < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        fwrite(buf, 1, (size_t)n, f);
        fflush(f);
    }
    fprintf(f, "======== session ended ========\n\n");
    fclose(f);
    close(read_fd);
    _exit(EXIT_SUCCESS);
}

int logger_start(void)
{
    int fds[2];
    if (mkdir(LOG_DIR, 0755) < 0 && errno != EEXIST)
        return -1;
    FILE *f = fopen(LOG_PATH, "a");
    if (!f)
        return -1;
    if (pipe(fds) < 0) {
        fclose(f);
        return -1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        fclose(f);
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0) {
        close(fds[1]);
        logger_child(fds[0], f);
    }
    fclose(f);
    close(fds[0]);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    log_fd = fds[1];
    logger_pid = pid;
    return 0;
}

void log_event(const char *fmt, ...)
{
    char msg[256];
    char line[320];
    char stamp[16];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(stamp, sizeof(stamp), "%H:%M:%S", &tm);
    int len = snprintf(line, sizeof(line), "[%s] %s\n", stamp, msg);
    if (len < 0)
        return;
    if (len >= (int)sizeof(line))
        len = sizeof(line) - 1;
    if (!hidden) {
        fputs(line, stdout);
        fflush(stdout);
    }
    if (log_fd >= 0) {
        ssize_t w = write(log_fd, line, (size_t)len);
        (void)w;
    }
}

void logger_hide(void)
{
    hidden = 1;
}

void logger_use_for_vm(void)
{
    if (hidden)
        dup2(log_fd, STDOUT_FILENO);
}

void logger_stop(void)
{
    if (log_fd >= 0) {
        close(log_fd);
        log_fd = -1;
    }
    if (logger_pid > 0) {
        waitpid(logger_pid, NULL, 0);
        logger_pid = -1;
    }
}
