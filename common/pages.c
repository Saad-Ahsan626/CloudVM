#include <string.h>
#include "pages.h"

int frames_for_ram(int ram_mb)
{
    int frames = ram_mb / RAM_PER_FRAME;
    if (frames < MIN_FRAMES)
        return MIN_FRAMES;
    if (frames > MAX_FRAMES)
        return MAX_FRAMES;
    return frames;
}

void memory_init(struct page_memory *m, int frames)
{
    memset(m, 0, sizeof(*m));
    m->frames = frames;
}

int page_access(struct page_memory *m, int policy, int page, int *evicted)
{
    *evicted = -1;
    m->clock++;
    for (int i = 0; i < m->used; i++) {
        if (m->page[i] == page) {
            if (policy == PAGE_LRU)
                m->stamp[i] = m->clock;
            return 0;
        }
    }

    int slot = 0;
    if (m->used < m->frames) {
        slot = m->used++;
    } else {
        for (int i = 1; i < m->frames; i++)
            if (m->stamp[i] < m->stamp[slot])
                slot = i;
        *evicted = m->page[slot];
    }
    m->page[slot] = page;
    m->stamp[slot] = m->clock;
    return 1;
}

int random_number(unsigned int *seed, int limit)
{
    *seed = *seed * 1103515245u + 12345u;
    return (int)((*seed / 65536u) % (unsigned int)limit);
}

int next_page(struct page_source *s)
{
    if (random_number(&s->seed, 100) < 5)
        s->base = random_number(&s->seed, PAGE_COUNT);
    if (random_number(&s->seed, 100) < 85)
        return (s->base + random_number(&s->seed, 4)) % PAGE_COUNT;
    return random_number(&s->seed, PAGE_COUNT);
}
