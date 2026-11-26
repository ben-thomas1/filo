#include "fs/dir.h"

#include "fs/path.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdalign.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static bool skip_entry(const char *name, bool show_hidden) {
    if (name[0] == '.' && (name[1] == '\0' || (name[1] == '.' && name[2] == '\0'))) {
        return true;
    }
    return !show_hidden && name[0] == '.';
}

static EntryType type_of(mode_t m) {
    if (S_ISDIR(m)) {
        return ENTRY_DIR;
    }
    if (S_ISREG(m)) {
        return ENTRY_FILE;
    }
    return ENTRY_OTHER;
}

static Entry make_entry(Arena *a, const char *dir, const struct dirent *e) {
    Entry en = { .name = arena_strdup(a, e->d_name) };

    char full[PATH_MAX];
    path_join(full, dir, e->d_name);

    struct stat st;
    if (lstat(full, &st) == 0) {
        en.size = st.st_size;
        en.mtime = st.st_mtime;
        en.mode = st.st_mode;
        en.is_symlink = S_ISLNK(st.st_mode);
        if (en.is_symlink) {
            struct stat target_st;
            en.type = stat(full, &target_st) == 0 ? type_of(target_st.st_mode) : ENTRY_OTHER;
        } else {
            en.type = type_of(st.st_mode);
        }
    } else {
        en.type = ENTRY_OTHER;
    }

    return en;
}

static int cmp_dirs_first(const Entry *a, const Entry *b) {
    if ((a->type == ENTRY_DIR) != (b->type == ENTRY_DIR)) {
        return a->type == ENTRY_DIR ? -1 : 1;
    }
    return 0;
}

static int cmp_name(const void *pa, const void *pb) {
    const Entry *a = pa;
    const Entry *b = pb;
    int dirs = cmp_dirs_first(a, b);
    if (dirs != 0) {
        return dirs;
    }
    return strcasecmp(a->name, b->name);
}

static int cmp_size(const void *pa, const void *pb) {
    const Entry *a = pa;
    const Entry *b = pb;
    int dirs = cmp_dirs_first(a, b);
    if (dirs != 0) {
        return dirs;
    }
    if (a->size != b->size) {
        return a->size > b->size ? -1 : 1;
    }
    return strcasecmp(a->name, b->name);
}

static int cmp_date(const void *pa, const void *pb) {
    const Entry *a = pa;
    const Entry *b = pb;
    int dirs = cmp_dirs_first(a, b);
    if (dirs != 0) {
        return dirs;
    }
    if (a->mtime != b->mtime) {
        return a->mtime > b->mtime ? -1 : 1;
    }
    return strcasecmp(a->name, b->name);
}

static void sort_entries(Entry *entries, size_t n, SortMode sort) {
    int (*cmp)(const void *, const void *) = cmp_name;
    if (sort == SORT_SIZE) {
        cmp = cmp_size;
    } else if (sort == SORT_DATE) {
        cmp = cmp_date;
    }
    qsort(entries, n, sizeof *entries, cmp);
}

int list_dir(Arena *arena, const char *path, SortMode sort, bool show_hidden,
             Entry **out, size_t *out_n) {
    if (!arena || !path || !out || !out_n) {
        errno = EINVAL;
        return -1;
    }

    DIR *d = opendir(path);
    if (!d) {
        return -1;
    }

    size_t n = 0;
    errno = 0;
    for (struct dirent *e; (e = readdir(d));) {
        if (!skip_entry(e->d_name, show_hidden)) {
            n++;
        }
    }

    if (errno != 0) {
        int err = errno;
        closedir(d);
        errno = err;
        return -1;
    }
    arena_reset(arena);
    Entry *entries = NULL;
    if (n > 0) {
        entries = arena_alloc(arena, n * sizeof *entries, alignof(Entry));
    }

    rewinddir(d);
    size_t i = 0;
    for (struct dirent *e; (e = readdir(d)) && i < n;) {
        if (skip_entry(e->d_name, show_hidden)) {
            continue;
        }
        entries[i++] = make_entry(arena, path, e);
    }

    closedir(d);
    if (i > 1) {
        sort_entries(entries, i, sort);
    }
    *out = entries;
    *out_n = i;
    return 0;
}
