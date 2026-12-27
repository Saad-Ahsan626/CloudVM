#ifndef LOGGER_H
#define LOGGER_H

int logger_start(void);
void log_event(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void logger_hide(void);
void logger_use_for_vm(void);
void logger_stop(void);

#endif
