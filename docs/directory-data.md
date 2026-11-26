# Directory data and memory

## Paths at the filesystem boundary

Filo passes NUL-terminated paths through buffers sized to `PATH_MAX`. `path_join` inserts a separator when needed. `path_normalize` processes components lexically, dropping duplicate separators and resolving `.` and `..`. For example, `a/../b` becomes `b` even if the path does not exist. `path_canonical` calls `realpath`, which requires an existing path and resolves symlinks. Navigation uses canonical absolute paths for the working directory and history. `path_basename` returns a pointer into its input, so the caller owns the lifetime of the string. The join and normalization helpers can truncate to the output buffer. Callers that must detect overflow need an explicit length check. [Path implementation](../src/fs/path.c) · [Path tests](../tests/test_path.c)

## Building a listing

`list_dir` opens the directory and counts eligible names. It always skips `.` and `..`, and skips other dot-prefixed names when hidden entries are disabled. Once the count succeeds, it resets the arena, allocates a contiguous array of `Entry`, rewinds the directory, and populates up to the counted number of rows. Concurrent changes can make the populated count differ from the first pass. Failure to open the directory leaves the previous listing intact. [Listing implementation](../src/fs/dir.c) · [Directory tests](../tests/test_dir.c)

Each entry owns a name in the same arena and stores size, modification time, mode, type, symlink status and selection. Metadata comes from `lstat`. For a symlink, a second `stat` determines the target type used for navigation. A link to a directory can therefore appear among the directories while its size and mode describe the link itself. Failed metadata lookup produces an entry of type `ENTRY_OTHER`. All three sort modes group directories first. Within each group they use case-insensitive name order, descending size, or newest modification time, with names breaking size and time ties. [Entry representation](../src/fs/entry.h) · [Sort comparators](../src/fs/dir.c)

## Arena ownership

`arena_create` reserves a private anonymous mapping. Allocation rounds the current offset up to a power-of-two alignment and advances it. Resetting an arena rewinds that offset and invalidates everything previously allocated from it. Destroying it unmaps the region. An invalid allocation or capacity overrun aborts the process. Each directory arena has a 256 MiB capacity. This is a virtual mapping, so opening a tab does not immediately touch 256 MiB of physical memory. The initial tab borrows the arena owned by `main`. Additional tabs own their mappings and release them when closed. [Arena implementation](../src/memory.c) · [Capacity settings](../src/config.h)

## Resolving a visible row

A `DirectoryView` has a canonical `listing` with `listing_count` entries. A filter allocates a separate array of `FilterMatch` records containing pointers into that listing and their scores. `n_entries` counts visible rows. Call `view_entry(view, row)` to read or modify an item selected by its screen row. Indexing `listing[row]` directly would address a different item once matches have been ranked. [View representation and accessor](../src/ui/app.h)

`fuzzy_score` walks the filename looking for a case-insensitive subsequence. Each matched character earns one point. Matches at the beginning, after a separator, and adjacent to the previous match receive bonuses. The filter sorts by descending score and breaks ties by the original listing order. Editing the query clears selection and reranks resident entries. Backspacing can recover previously excluded entries without another filesystem scan. Refresh frees the match array and rebuilds it against the new listing. Anything that must survive refresh, such as a pending delete confirmation, must retain names or paths independently. [Matcher](../src/fuzzy.c) · [Filter lifecycle](../src/ui/app.c) · [Scoring tests](../tests/test_fuzzy.c)
