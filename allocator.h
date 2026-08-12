#ifndef ALLOCATOR_H
#define ALLOCATOR_H

#include <stddef.h>

void *an_malloc(size_t size);
void an_free(void *ptr);
void *an_calloc(size_t count, size_t size);
void *an_realloc(void *ptr, size_t size);

typedef struct allocator_stats {
    size_t blocks;
    size_t pages;
    size_t allocated_bytes;
    size_t free_bytes;
} allocator_stats_t;

int an_get_stats(allocator_stats_t *out);
void an_dump(void);

#endif
