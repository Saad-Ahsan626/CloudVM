#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include "buffer.h"

static struct vm_request items[BUF_SIZE];
static int head;
static int tail;
static int closed;
static sem_t empty_slots;
static sem_t full_slots;
static pthread_mutex_t buf_lock = PTHREAD_MUTEX_INITIALIZER;

static int wait_sem(sem_t *s)
{
    while (sem_wait(s) < 0) {
        if (errno != EINTR)
            return -1;
    }
    return 0;
}

void buf_init(void)
{
    head = 0;
    tail = 0;
    closed = 0;
    sem_init(&empty_slots, 0, BUF_SIZE);
    sem_init(&full_slots, 0, 0);
}

int buf_put(const struct vm_request *req)
{
    if (wait_sem(&empty_slots) < 0)
        return -1;
    pthread_mutex_lock(&buf_lock);
    if (closed) {
        pthread_mutex_unlock(&buf_lock);
        sem_post(&empty_slots);
        return -1;
    }
    items[tail] = *req;
    tail = (tail + 1) % BUF_SIZE;
    pthread_mutex_unlock(&buf_lock);
    sem_post(&full_slots);
    return 0;
}

int buf_get(struct vm_request *req)
{
    if (wait_sem(&full_slots) < 0)
        return -1;
    pthread_mutex_lock(&buf_lock);
    if (closed) {
        pthread_mutex_unlock(&buf_lock);
        sem_post(&full_slots);
        return -1;
    }
    *req = items[head];
    head = (head + 1) % BUF_SIZE;
    pthread_mutex_unlock(&buf_lock);
    sem_post(&empty_slots);
    return 0;
}

void buf_close(void)
{
    pthread_mutex_lock(&buf_lock);
    closed = 1;
    pthread_mutex_unlock(&buf_lock);
    sem_post(&full_slots);
    sem_post(&empty_slots);
}

void buf_destroy(void)
{
    sem_destroy(&empty_slots);
    sem_destroy(&full_slots);
}
