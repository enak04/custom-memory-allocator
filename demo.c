#include "allocator.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    puts("=== Custom malloc demo ===");

    char *a = an_malloc(32);
    char *b = an_malloc(128);
    char *c = an_malloc(64);

    strcpy(a, "hello");
    strcpy(b, "this memory came from our allocator");
    strcpy(c, "best-fit + splitting");

    printf("a = %s\n", a);
    printf("b = %s\n", b);
    printf("c = %s\n\n", c);

    puts("Heap before frees:");
    an_dump();

    an_free(b);

    puts("\nHeap after freeing b:");
    an_dump();

    void *d = an_malloc(100);
    printf("\n100-byte allocation reused address: %s\n",
           d == b ? "YES" : "NO");

    an_free(a);
    an_free(c);
    an_free(d);

    puts("\nHeap after coalescing:");
    an_dump();

    return 0;
}
