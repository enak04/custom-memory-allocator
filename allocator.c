#define _DEFAULT_SOURCE
#include "allocator.h"

#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define PAGE_SIZE 4096UL
#define HEAP_MAGIC 0x4D414C4CUL   /* "MALL" */
#define BLOCK_MAGIC 0xB10C0B10UL
#define ALIGNMENT (sizeof(max_align_t))

typedef struct block {
    uint32_t magic;
    uint32_t in_use;
    size_t size;                 /* user payload bytes */
    struct block *prev;
    struct block *next;
} block_t;

typedef struct {
    uint64_t magic;
    size_t pages;
    size_t blocks;
    pthread_mutex_t lock;
} heap_header_t;

static void *heap_start = NULL;
static heap_header_t *heap = NULL;
static block_t *first_block = NULL;
static pthread_mutex_t init_lock = PTHREAD_MUTEX_INITIALIZER;

static size_t align_up(size_t n) {
    size_t rem = n % ALIGNMENT;
    return rem ? n + (ALIGNMENT - rem) : n;
}

static void *block_payload(block_t *b) {
    return (char *)b + sizeof(block_t);
}

static block_t *payload_block(void *ptr) {
    return (block_t *)((char *)ptr - sizeof(block_t));
}

static block_t *last_block(void) {
    block_t *b = first_block;
    if (!b) return NULL;
    while (b->next) b = b->next;
    return b;
}

static int grow_heap(size_t bytes) {
    size_t pages = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    if (pages == 0) pages = 1;

    if (sbrk((intptr_t)(pages * PAGE_SIZE)) == (void *)-1)
        return -1;

    heap->pages += pages;
    return 0;
}

static int initialize_heap(void) {
    pthread_mutex_lock(&init_lock);

    if (heap != NULL) {
        pthread_mutex_unlock(&init_lock);
        return 0;
    }

    void *start = sbrk(0);
    if (start == (void *)-1) {
        pthread_mutex_unlock(&init_lock);
        return -1;
    }

    size_t initial = PAGE_SIZE;
    if (sbrk((intptr_t)initial) == (void *)-1) {
        pthread_mutex_unlock(&init_lock);
        return -1;
    }

    heap_start = start;
    heap = (heap_header_t *)start;
    heap->magic = HEAP_MAGIC;
    heap->pages = 1;
    heap->blocks = 1;
    pthread_mutex_init(&heap->lock, NULL);

    first_block = (block_t *)((char *)heap + sizeof(heap_header_t));
    first_block->magic = BLOCK_MAGIC;
    first_block->in_use = 0;
    first_block->prev = NULL;
    first_block->next = NULL;
    first_block->size =
        PAGE_SIZE - sizeof(heap_header_t) - sizeof(block_t);

    pthread_mutex_unlock(&init_lock);
    return 0;
}

static block_t *find_best_fit(size_t size) {
    block_t *best = NULL;
    for (block_t *b = first_block; b; b = b->next) {
        assert(b->magic == BLOCK_MAGIC);
        if (!b->in_use && b->size >= size) {
            if (!best || b->size < best->size)
                best = b;
        }
    }
    return best;
}

static int split_block(block_t *b, size_t size) {
    if (b->size <= size + sizeof(block_t) + ALIGNMENT)
        return 0;

    block_t *new_block =
        (block_t *)((char *)block_payload(b) + size);

    new_block->magic = BLOCK_MAGIC;
    new_block->in_use = 0;
    new_block->size = b->size - size - sizeof(block_t);
    new_block->prev = b;
    new_block->next = b->next;

    if (new_block->next)
        new_block->next->prev = new_block;

    b->next = new_block;
    b->size = size;
    heap->blocks++;
    return 1;
}

static void coalesce(block_t *b) {
    if (b->next && !b->next->in_use) {
        block_t *n = b->next;
        b->size += sizeof(block_t) + n->size;
        b->next = n->next;
        if (b->next) b->next->prev = b;
        heap->blocks--;
    }

    if (b->prev && !b->prev->in_use) {
        block_t *p = b->prev;
        p->size += sizeof(block_t) + b->size;
        p->next = b->next;
        if (p->next) p->next->prev = p;
        heap->blocks--;
        b = p;
    }
}

/*
 * Return whole pages to the OS when the tail of the heap is unused.
 * We always retain at least one page for the allocator metadata.
 */
static void shrink_heap(void) {
    block_t *last = last_block();
    if (!last || last->in_use) return;

    char *heap_end = (char *)sbrk(0);
    char *free_end = (char *)last + sizeof(block_t) + last->size;

    if (free_end != heap_end) return;

    size_t removable = last->size / PAGE_SIZE;
    if (removable == 0 || heap->pages <= 1) return;

    size_t max_pages = heap->pages - 1;
    if (removable > max_pages) removable = max_pages;

    if (removable == 0) return;

    size_t bytes = removable * PAGE_SIZE;
    size_t new_size = last->size - bytes;

    if (new_size < ALIGNMENT) return;

    if (sbrk(-(intptr_t)bytes) == (void *)-1)
        return;

    last->size = new_size;
    heap->pages -= removable;
}

void *an_malloc(size_t size) {
    if (size == 0) return NULL;
    if (initialize_heap() != 0) return NULL;

    size = align_up(size);

    pthread_mutex_lock(&heap->lock);

    block_t *b = find_best_fit(size);

    if (!b) {
        block_t *tail = last_block();
        size_t needed = size + sizeof(block_t);

        if (!tail) {
            pthread_mutex_unlock(&heap->lock);
            return NULL;
        }

        if (tail->in_use) {
            size_t grow = needed;
            if (grow_heap(grow) != 0) {
                pthread_mutex_unlock(&heap->lock);
                return NULL;
            }

            block_t *new_block =
                (block_t *)((char *)tail + sizeof(block_t) + tail->size);

            new_block->magic = BLOCK_MAGIC;
            new_block->in_use = 0;
            new_block->size = 0; /* computed from the new program break below */
            new_block->prev = tail;
            new_block->next = NULL;
            tail->next = new_block;
            heap->blocks++;

            char *end = (char *)sbrk(0);
            new_block->size =
                (size_t)(end - (char *)block_payload(new_block));

            b = new_block;
        } else {
            while (tail->size < size) {
                size_t missing = size - tail->size;
                if (grow_heap(missing) != 0) {
                    pthread_mutex_unlock(&heap->lock);
                    return NULL;
                }
                tail->size +=
                    ((missing + PAGE_SIZE - 1) / PAGE_SIZE) * PAGE_SIZE;
            }
            b = tail;
        }
    }

    b->in_use = 1;
    split_block(b, size);

    void *result = block_payload(b);
    pthread_mutex_unlock(&heap->lock);
    return result;
}

void an_free(void *ptr) {
    if (!ptr || !heap) return;

    pthread_mutex_lock(&heap->lock);

    block_t *b = payload_block(ptr);

    if (b->magic != BLOCK_MAGIC || !b->in_use) {
        pthread_mutex_unlock(&heap->lock);
        return;
    }

    b->in_use = 0;
    memset(ptr, 0, b->size);
    coalesce(b);
    shrink_heap();

    pthread_mutex_unlock(&heap->lock);
}

void *an_calloc(size_t count, size_t size) {
    if (count != 0 && size > SIZE_MAX / count)
        return NULL;

    size_t total = count * size;
    void *p = an_malloc(total);
    if (p) memset(p, 0, total);
    return p;
}

void *an_realloc(void *ptr, size_t size) {
    if (!ptr) return an_malloc(size);
    if (size == 0) {
        an_free(ptr);
        return NULL;
    }

    block_t *old = payload_block(ptr);
    if (old->magic != BLOCK_MAGIC || !old->in_use)
        return NULL;

    if (old->size >= size)
        return ptr;

    void *new_ptr = an_malloc(size);
    if (!new_ptr) return NULL;

    memcpy(new_ptr, ptr, old->size);
    an_free(ptr);
    return new_ptr;
}

int an_get_stats(allocator_stats_t *out) {
    if (!out || !heap) return -1;

    pthread_mutex_lock(&heap->lock);

    out->blocks = heap->blocks;
    out->pages = heap->pages;
    out->allocated_bytes = 0;
    out->free_bytes = 0;

    for (block_t *b = first_block; b; b = b->next) {
        if (b->in_use)
            out->allocated_bytes += b->size;
        else
            out->free_bytes += b->size;
    }

    pthread_mutex_unlock(&heap->lock);
    return 0;
}

void an_dump(void) {
    if (!heap) {
        puts("allocator: not initialized");
        return;
    }

    pthread_mutex_lock(&heap->lock);
    printf("allocator: pages=%zu blocks=%zu\n",
           heap->pages, heap->blocks);

    size_t i = 0;
    for (block_t *b = first_block; b; b = b->next, ++i) {
        printf("  [%zu] %p size=%zu %s prev=%p next=%p\n",
               i, block_payload(b), b->size,
               b->in_use ? "USED" : "FREE",
               (void *)b->prev, (void *)b->next);
    }

    pthread_mutex_unlock(&heap->lock);
}
