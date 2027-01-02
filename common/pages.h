#ifndef PAGES_H
#define PAGES_H

#define PAGE_COUNT 16
#define MIN_FRAMES 2
#define MAX_FRAMES 8
#define RAM_PER_FRAME 128

enum page_policy {
    PAGE_FIFO,
    PAGE_LRU
};

struct page_memory {
    int frames;
    int used;
    long clock;
    int page[MAX_FRAMES];
    long stamp[MAX_FRAMES];
};

struct page_source {
    unsigned int seed;
    int base;
};

int frames_for_ram(int ram_mb);
void memory_init(struct page_memory *m, int frames);
int page_access(struct page_memory *m, int policy, int page, int *evicted);
int random_number(unsigned int *seed, int limit);
int next_page(struct page_source *s);

#endif
