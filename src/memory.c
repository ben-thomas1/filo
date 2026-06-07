#include "memory.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS MAP_ANON
#endif

static bool is_power_of_two(size_t n) {
    return n != 0 && (n & (n - 1)) == 0;
}

Arena arena_create(size_t cap) {
    void *p = mmap(NULL, cap, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        perror("mmap");
        abort();
    }
    return (Arena){ .base = p, .off = 0, .cap = cap };
}

void *arena_alloc(Arena *a, size_t n, size_t align) {
    if (!a || !a->base || !is_power_of_two(align)) {
        errno = EINVAL;
        abort();
    }

    size_t p = (a->off + (align - 1)) & ~(align - 1);
    if (p > a->cap || n > a->cap - p) {
        errno = ENOMEM;
        abort();
    }

    a->off = p + n;
    return a->base + p;
}

char *arena_strdup(Arena *a, const char *s) {
    size_t n = strlen(s) + 1;
    char *d = arena_alloc(a, n, 1);
    memcpy(d, s, n);
    return d;
}

void arena_reset(Arena *a) {
    if (a) {
        a->off = 0;
    }
}

void arena_destroy(Arena *a) {
    if (!a || !a->base) {
        return;
    }
    if (munmap(a->base, a->cap) != 0) {
        perror("munmap");
    }
    *a = (Arena){};
}
