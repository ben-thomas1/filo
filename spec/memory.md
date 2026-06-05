# memory — allocation model

**Module:** `src/memory.{c,h}`
**Decisions:** D1, D2 (see [`spec/README.md`](README.md))

The whole program has exactly **one runtime allocator** and **one static state
struct**. This is the most important contract in the codebase; everything else
assumes it.

```
┌──────────────────────────────────────────────────────────────┐
│  static App app;        ← ALL session-lived state (BSS)        │
│                           fixed-size fields, no allocator       │
│                           cwd, typed-path, history, scroll,     │
│                           cursor, sort mode, dirty flag, vk     │
│                           handles                                │
├──────────────────────────────────────────────────────────────┤
│  per_dir_arena          ← the ONLY runtime allocation           │
│                           mmap'd, demand-paged, reset on nav     │
│                           holds Entry[] + every filename string  │
└──────────────────────────────────────────────────────────────┘
```

## Why this split (D1)

An arena (a bump allocator) earns its keep only when you have **a variable
number of variable-sized allocations sharing one lifetime**. In filo that
describes exactly one thing: the current directory's entry list, whose size is
unknowable until `readdir` runs.

Everything *session*-lived is bounded at compile time and therefore needs no
allocator at all:

| State | Bound | Storage |
|---|---|---|
| `cwd` | `PATH_MAX` | `char[]` in `App` |
| typed-path buffer | `PATH_MAX` | `char[]` in `App` |
| back/forward history | `MAX_HISTORY` × `PATH_MAX` | `char[][]` in `App` |
| scroll / cursor / sort / flags | scalar | fields in `App` |
| selection | per-current-dir → lives on `Entry` | per-dir arena (D6) |

So session state is a single `static App app;` in BSS (zero-initialized, no
runtime cost), and the per-directory arena is the only allocator.

> History stores full `PATH_MAX` strings inline. That wastes memory (most paths
> are ~40 bytes, not 1024) but it is static and trivial. A packed string pool is
> a deferred optimization — not worth a second allocator in v1.

## Why `mmap`, not `malloc` (D2)

To avoid the "arena exhausted → crash" failure mode (acceptable for v1, but we
still want headroom) the per-dir arena is reserved **generously** — e.g. 256 MB.
`mmap(MAP_ANON)` makes that nearly free because the memory is **demand-paged**:

```
arena_create(256 MB)   → virtual reservation only; ~0 physical pages backing it
write entry 1          → kernel faults in ONE 4 KB page
…
a 30-entry directory   → touches ~2 pages = 8 KB physical, despite a 256 MB span
```

`malloc(256MB)` (especially if zeroed) commits far more eagerly. With `mmap` you
get "reserve huge, pay only for what you touch" for free.

## API

```c
// memory.h
typedef struct { uint8_t *base; size_t off, cap; } Arena;

[[nodiscard]] Arena arena_create(size_t cap);                  // mmap(MAP_ANON)
void  *arena_alloc (Arena *a, size_t n, size_t align);          // bump; crash if over
char  *arena_strdup(Arena *a, const char *s);                   // copy a NUL-term string
void   arena_reset (Arena *a);                                  // off = 0 (+ optional madvise)
void   arena_destroy(Arena *a);                                 // munmap
```

### Implementation sketch

```c
Arena arena_create(size_t cap) {
    void *p = mmap(NULL, cap, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) { perror("mmap"); abort(); }   // startup-only; OK to abort
    return (Arena){ .base = p, .off = 0, .cap = cap };
}

void *arena_alloc(Arena *a, size_t n, size_t align) {
    size_t p = (a->off + (align - 1)) & ~(align - 1);   // align up (align = power of two)
    if (p + n > a->cap) { abort(); }                    // v1: exhaustion crashes (D2 / §8.1)
    a->off = p + n;
    return a->base + p;
}

char *arena_strdup(Arena *a, const char *s) {
    size_t n = strlen(s) + 1;
    char  *d = arena_alloc(a, n, 1);
    memcpy(d, s, n);
    return d;
}

void arena_reset(Arena *a) {
    a->off = 0;
    // Optional: madvise(a->base, a->cap, MADV_DONTNEED) to hand physical pages
    // back to the OS between very large directories. Default: keep them resident
    // for fast reuse.
}

void arena_destroy(Arena *a) { munmap(a->base, a->cap); }
```

## Lifecycle

```
main()
  app = (App){0};                          // BSS, already zero — explicit for clarity
  per_dir = arena_create(PER_DIR_BYTES);   // the one allocator
  …
  // every navigation:
  arena_reset(&per_dir);                   // old Entry[] + names vanish in one move
  list_dir(&per_dir, app.cwd);             // refill (see fs/dir.md)
  …
  arena_destroy(&per_dir);                 // or just let the OS reclaim on exit
```

`arena_reset` is what makes navigation O(1) to free: no per-entry `free`, no leak,
no fragmentation. **This is the single reason entry strings must not live in
`App`** — they would dangle (or need manual freeing) the moment you navigate.

## Alignment notes

- `arena_alloc` aligns to the requested power-of-two boundary. `Entry[]` is
  allocated with `alignof(Entry)`; name strings with `1`.
- The two-pass `list_dir` (fs/dir.md) allocates the contiguous `Entry[N]` block
  *first*, then `arena_strdup`s names after it, so `Entry` indexing stays valid
  and the array is one cache-friendly run.

## Invariants

1. No `malloc`/`calloc`/`realloc`/`free` anywhere after startup.
2. Pointers into `per_dir` are valid only until the next `arena_reset`. Nothing
   in `App` may hold such a pointer across a navigation **except** `app.entries`
   / `app.n_entries`, which are refreshed by `list_dir` on every navigation.
3. `App` is the sole owner of session lifetime; it holds no heap pointers.
