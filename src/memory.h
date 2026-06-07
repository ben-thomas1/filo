#ifndef FILO_MEMORY_H
#define FILO_MEMORY_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *base;
    size_t off;
    size_t cap;
} Arena;

[[nodiscard]] Arena arena_create(size_t cap);
void *arena_alloc(Arena *a, size_t n, size_t align);
char *arena_strdup(Arena *a, const char *s);
void arena_reset(Arena *a);
void arena_destroy(Arena *a);

#endif
