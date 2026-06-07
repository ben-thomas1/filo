#include "config.h"
#include "memory.h"
#include "ui/app.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *entry_type_name(EntryType type) {
    switch (type) {
    case ENTRY_FILE:
        return "file";
    case ENTRY_DIR:
        return "dir";
    case ENTRY_OTHER:
        return "other";
    }
    return "other";
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : ".";
    Arena arena = arena_create(PER_DIR_BYTES);

    if (app_init(&app, &arena, path) != 0) {
        fprintf(stderr, "filo: cannot list '%s': %s\n", path, strerror(errno));
        arena_destroy(&arena);
        return 1;
    }

    for (size_t i = 0; i < app.n_entries; i++) {
        printf("%-5s %10lld %s%s\n",
               entry_type_name(app.entries[i].type),
               (long long)app.entries[i].size,
               app.entries[i].name,
               app.entries[i].is_symlink ? "@" : "");
    }

    arena_destroy(&arena);
    return 0;
}
