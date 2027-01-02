#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "diskio.h"
#include "logger.h"
#include "pages.h"

#define BLOCK_SIZE 4096
#define PATH_SIZE 64

struct disk_block {
    int vm_id;
    int number;
    int writes;
    char data[BLOCK_SIZE - 3 * sizeof(int)];
};

static pthread_mutex_t disk_lock = PTHREAD_MUTEX_INITIALIZER;

static void image_path(char *path, int vm_id)
{
    snprintf(path, PATH_SIZE, DATA_DIR "/vm%d.img", vm_id);
}

static int read_block(int fd, int number, struct disk_block *b)
{
    if (lseek(fd, (off_t)number * BLOCK_SIZE, SEEK_SET) < 0)
        return -1;
    return read(fd, b, BLOCK_SIZE) == BLOCK_SIZE ? 0 : -1;
}

static int write_block(int fd, int number, const struct disk_block *b)
{
    if (lseek(fd, (off_t)number * BLOCK_SIZE, SEEK_SET) < 0)
        return -1;
    return write(fd, b, BLOCK_SIZE) == BLOCK_SIZE ? 0 : -1;
}

static int set_size(int fd, off_t size)
{
    if (lseek(fd, size - 1, SEEK_SET) < 0)
        return -1;
    return write(fd, "", 1) == 1 ? 0 : -1;
}

int disk_start(void)
{
    char path[PATH_SIZE];
    if (mkdir(DATA_DIR, 0755) < 0 && errno != EEXIST)
        return -1;
    for (int id = 1; id <= MAX_VMS; id++) {
        image_path(path, id);
        unlink(path);
    }
    int fd = open(RECORD_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0)
        return -1;
    close(fd);
    return 0;
}

int disk_create(int vm_id, int disk_mb)
{
    char path[PATH_SIZE];
    struct disk_block b;
    int result = 0;
    image_path(path, vm_id);

    pthread_mutex_lock(&disk_lock);
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        pthread_mutex_unlock(&disk_lock);
        return -1;
    }
    for (int i = 0; i < PAGE_COUNT && result == 0; i++) {
        memset(&b, 0, sizeof(b));
        b.vm_id = vm_id;
        b.number = i;
        result = write_block(fd, i, &b);
    }
    if (result == 0)
        result = set_size(fd, (off_t)disk_mb * 1024 * 1024);
    close(fd);
    if (result < 0)
        unlink(path);
    pthread_mutex_unlock(&disk_lock);
    return result;
}

static int save_page(int fd, int vm_id, int number)
{
    struct disk_block b;
    if (read_block(fd, number, &b) < 0 || b.vm_id != vm_id || b.number != number)
        return -1;
    b.writes++;
    snprintf(b.data, sizeof(b.data), "vm%d page %d saved %d times", vm_id, number, b.writes);
    return write_block(fd, number, &b);
}

int disk_swap(int vm_id, int page_out, int page_in)
{
    char path[PATH_SIZE];
    struct disk_block b;
    int result = 0;
    image_path(path, vm_id);

    pthread_mutex_lock(&disk_lock);
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        result = errno == ENOENT ? 0 : -1;
        pthread_mutex_unlock(&disk_lock);
        return result;
    }
    if (page_out >= 0)
        result = save_page(fd, vm_id, page_out);
    if (result == 0)
        result = read_block(fd, page_in, &b);
    if (result == 0 && (b.vm_id != vm_id || b.number != page_in))
        result = -1;
    close(fd);
    pthread_mutex_unlock(&disk_lock);
    return result;
}

static int copy_image(int from, int to)
{
    struct disk_block b;
    for (int i = 0; i < PAGE_COUNT; i++)
        if (read_block(from, i, &b) < 0 || write_block(to, i, &b) < 0)
            return -1;
    off_t size = lseek(from, 0, SEEK_END);
    if (size < 0)
        return -1;
    return set_size(to, size);
}

int disk_snapshot(int vm_id)
{
    char path[PATH_SIZE];
    char copy[PATH_SIZE];
    int result = -1;
    image_path(path, vm_id);
    snprintf(copy, sizeof(copy), DATA_DIR "/vm%d_snapshot.img", vm_id);

    pthread_mutex_lock(&disk_lock);
    int from = open(path, O_RDONLY | O_CLOEXEC);
    int to = open(copy, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (from >= 0 && to >= 0)
        result = copy_image(from, to);
    if (from >= 0)
        close(from);
    if (to >= 0)
        close(to);
    if (result < 0 && to >= 0)
        unlink(copy);
    pthread_mutex_unlock(&disk_lock);
    return result;
}

void disk_delete(int vm_id)
{
    char path[PATH_SIZE];
    image_path(path, vm_id);
    pthread_mutex_lock(&disk_lock);
    unlink(path);
    pthread_mutex_unlock(&disk_lock);
}

void record_save(const struct vm *v)
{
    struct vm_record r;
    memset(&r, 0, sizeof(r));
    r.id = v->id;
    r.state = v->state;
    r.vcpus = v->vcpus;
    r.ram_mb = v->ram_mb;
    r.disk_mb = v->disk_mb;
    r.priority = v->priority;
    r.burst_ms = v->burst_ms;
    r.fifo_faults = v->fifo_faults;
    r.lru_faults = v->lru_faults;
    r.waiting_ms = v->waiting_ms;
    r.turnaround_ms = v->turnaround_ms;

    int saved = 0;
    pthread_mutex_lock(&disk_lock);
    int fd = open(RECORD_PATH, O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
    if (fd >= 0) {
        if (lseek(fd, (off_t)(v->id - 1) * (off_t)sizeof(r), SEEK_SET) >= 0)
            saved = write(fd, &r, sizeof(r)) == (ssize_t)sizeof(r);
        close(fd);
    }
    pthread_mutex_unlock(&disk_lock);
    if (!saved)
        log_event("DISK error: record of vm%d not saved", v->id);
}
