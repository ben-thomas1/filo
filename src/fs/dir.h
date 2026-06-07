#ifndef FILO_FS_DIR_H
#define FILO_FS_DIR_H

#include "fs/entry.h"
#include "memory.h"

#include <stddef.h>

typedef enum {
    SORT_NAME,
    SORT_SIZE,
    SORT_DATE,
} SortMode;

[[nodiscard]] int list_dir(Arena *arena, const char *path,
                           SortMode sort, bool show_hidden,
                           Entry **out, size_t *out_n);

#endif
