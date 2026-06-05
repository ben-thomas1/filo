# fs/entry — the Entry struct

**Module:** `src/fs/entry.h` (header only)
**Decisions:** D6 (see [`spec/README.md`](../README.md))

The in-memory representation of one directory entry. Pure data, no GUI. The whole
`Entry[]` for a directory lives in the per-dir arena and is wiped on navigation
([`memory.md`](../memory.md)).

```c
// fs/entry.h
typedef enum { ENTRY_FILE, ENTRY_DIR, ENTRY_OTHER } EntryType;

typedef struct {
    char     *name;        // basename; points into the per-dir arena (arena_strdup)
    off_t     size;        // bytes (st_size); meaningful for files
    time_t    mtime;       // st_mtime
    mode_t    mode;        // st_mode bits (permissions + type)
    EntryType type;        // coarse kind for display/sort/navigation
    bool      is_symlink;  // from lstat; if it resolves, `type` reflects the TARGET
    bool      selected;    // selection state (D6)
} Entry;
```

## Field notes

- **`name` is a basename**, not a full path. The full path is reconstructed on
  demand by joining `app.cwd + name` ([`path.md`](path.md)) — avoids storing a
  redundant `PATH_MAX` per entry.
- **`name` points into the per-dir arena.** Valid only until the next
  `arena_reset`. Never copy an `Entry*` into `App` across a navigation.
- **`is_symlink` comes from `lstat`** (which does not follow the link). If the
  link target can be resolved, `type` is set from the target so a symlink to a
  directory still navigates like a directory; `is_symlink` stays true for display
  (e.g. an arrow badge later).

## Selection lives on the Entry (D6)

Selection is **per-current-directory** state: it must reset the moment you
navigate away. Putting `bool selected` on the `Entry` makes that automatic —
selection vanishes with the arena on `arena_reset`, no extra bookkeeping.

```
navigate away → arena_reset → Entry[] gone → selection gone   (free, correct)
```

The *cursor* and *shift-select anchor* are single indices, not per-entry, so they
live in `App` (`app.cursor`). They index into `app.entries`, and are clamped /
reset to 0 by `list_dir` on each navigation.

> Contrast with a separate selection bitset in `App`: that would have to be
> explicitly cleared and re-sized on every navigation. The per-Entry flag avoids
> both.

## Sorting

`Entry[]` is sorted in place by `fs/dir.c` after loading. The sort key is
`app.sort` (name / size / date), with directories conventionally grouped first.
See [`dir.md`](dir.md) for the comparators.
