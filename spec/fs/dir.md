# fs/dir — list_dir()

**Module:** `src/fs/dir.{c,h}`
**Decisions:** D3, D4, D5 (see [`spec/README.md`](../README.md))

Reads a directory into a sorted `Entry[]` in the per-dir arena. Pure, GUI-free,
independently unit-testable — built and tested in parallel with the graphics
climb (see the timeline).

## Contract

```c
// fs/dir.h
[[nodiscard]] int list_dir(Arena *arena, const char *path,
                           SortMode sort, bool show_hidden,
                           Entry **out, size_t *out_n);
```

- Resets `arena`, reads `path`, fills a contiguous `Entry[*out_n]` allocated from
  `arena`, sorts it, and returns `0` on success (negative + `errno` on failure).
- The directory is **fully loaded** (D3) — no streaming/lazy reads in v1.

## Two-pass build (D4)

`readdir` yields entries one at a time and the count is unknown up front. To get
a contiguous, index-able `Entry[]` (and keep name strings packed after it in the
arena), count first, then fill:

```c
int list_dir(Arena *a, const char *path, SortMode sort, bool show_hidden,
             Entry **out, size_t *out_n) {
    arena_reset(a);                                   // wipe previous listing (memory.md)

    DIR *d = opendir(path);
    if (!d) return -1;                                // errno set by opendir

    // PASS 1 — count (respecting the hidden-files filter so the array is exact)
    size_t n = 0;
    for (struct dirent *e; (e = readdir(d)); ) {
        if (skip(e->d_name, show_hidden)) continue;   // "." ".." and dotfiles per flag
        n++;
    }

    Entry *entries = arena_alloc(a, n * sizeof(Entry), alignof(Entry));

    // PASS 2 — fill
    rewinddir(d);
    size_t i = 0;
    for (struct dirent *e; (e = readdir(d)) && i < n; ) {
        if (skip(e->d_name, show_hidden)) continue;
        entries[i] = make_entry(a, path, e);          // arena_strdup name + type/stat
        i++;
    }
    closedir(d);

    sort_entries(entries, n, sort);                   // in place
    *out = entries; *out_n = n;
    return 0;
}
```

> `n` from pass 1 and the fill count in pass 2 can differ if the directory
> changes between passes (a race). The `i < n` guard and re-checking `skip`
> keep it safe; any shortfall just leaves a few unused trailing slots. v1
> accepts this (no live-watch); a stricter v2 would snapshot.

## Type resolution: d_type with lstat fallback (D5)

`struct dirent.d_type` is a cheap hint but **not guaranteed** on all filesystems
(returns `DT_UNKNOWN`). Fall back to `lstat` — and use `lstat`, not `stat`, so
symlinks are *detected* rather than silently followed (the §2.1 lesson).

```c
static Entry make_entry(Arena *a, const char *dir, struct dirent *e) {
    Entry en = { .name = arena_strdup(a, e->d_name) };

    bool need_stat = (e->d_type == DT_UNKNOWN);
    en.is_symlink  = (e->d_type == DT_LNK);

    // We need size/mtime/mode for display+sort anyway, so we lstat regardless;
    // d_type just lets us skip a follow-up stat for the type classification.
    char full[PATH_MAX];
    path_join(full, dir, e->d_name);                  // path.md
    struct stat st;
    if (lstat(full, &st) == 0) {
        en.size = st.st_size; en.mtime = st.st_mtime; en.mode = st.st_mode;
        en.is_symlink = S_ISLNK(st.st_mode);
        if (en.is_symlink) {                          // resolve target type for navigation
            struct stat tst;
            en.type = (stat(full, &tst) == 0) ? type_of(tst.st_mode) : ENTRY_OTHER;
        } else {
            en.type = type_of(st.st_mode);
        }
    } else {
        en.type = ENTRY_OTHER;                        // dangling symlink / permission
    }
    (void)need_stat;
    return en;
}

static EntryType type_of(mode_t m) {
    if (S_ISDIR(m))  return ENTRY_DIR;
    if (S_ISREG(m))  return ENTRY_FILE;
    return ENTRY_OTHER;
}
```

## Sorting

Comparators selected by `SortMode`; directories grouped first by convention.

```c
typedef enum { SORT_NAME, SORT_SIZE, SORT_DATE } SortMode;

static int cmp_name(const void *pa, const void *pb) {
    const Entry *a = pa, *b = pb;
    if ((a->type==ENTRY_DIR) != (b->type==ENTRY_DIR))     // dirs first
        return (a->type==ENTRY_DIR) ? -1 : 1;
    return strcasecmp(a->name, b->name);
}
// cmp_size: by .size desc; cmp_date: by .mtime desc — both dirs-first.

static void sort_entries(Entry *e, size_t n, SortMode s) {
    qsort(e, n, sizeof *e,
          s==SORT_SIZE ? cmp_size : s==SORT_DATE ? cmp_date : cmp_name);
}
```

## The `skip` filter

```c
static bool skip(const char *name, bool show_hidden) {
    if (name[0]=='.' && (name[1]=='\0' || (name[1]=='.'&&name[2]=='\0')))
        return true;                                  // always skip "." and ".."
    if (!show_hidden && name[0]=='.') return true;    // dotfiles, toggleable
    return false;
}
```

## Testing (parallel track, see timeline M5)

`fs/dir.c` has **zero graphics dependencies** and can be unit-tested against
fixture directories before any Vulkan exists:
- empty dir → `n == 0`
- known fixture → expected names/types/order per sort mode
- a symlink → `is_symlink == true`, `type` from the target
- a dir on a `DT_UNKNOWN` filesystem → types still correct (lstat path)

## Public interface

```c
[[nodiscard]] int list_dir(Arena *arena, const char *path,
                           SortMode sort, bool show_hidden,
                           Entry **out, size_t *out_n);
```
