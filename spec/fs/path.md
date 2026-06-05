# fs/path — join / normalize / realpath

**Module:** `src/fs/path.{c,h}`
**Decisions:** (cross-cutting; supports D3–D5 navigation)

Path string manipulation. Pure, GUI-free, unit-testable. All buffers are
`PATH_MAX`-bounded (no allocation — fits the [`memory.md`](../memory.md) model:
paths are session-bounded or transient stack buffers).

## Contract

```c
// fs/path.h
void              path_join(char out[PATH_MAX], const char *dir, const char *name);
void              path_normalize(char out[PATH_MAX], const char *in);    // collapse . / ..
[[nodiscard]] int path_canonical(char out[PATH_MAX], const char *in);    // realpath()
void              path_parent(char out[PATH_MAX], const char *in);       // go up one ("..")
const char       *path_basename(const char *in);                        // last component
```

## `path_join`

Joins a directory and a name with exactly one separator, truncating safely at
`PATH_MAX`.

```c
void path_join(char out[PATH_MAX], const char *dir, const char *name) {
    size_t dl = strlen(dir);
    bool sep = (dl > 0 && dir[dl-1] == '/');
    snprintf(out, PATH_MAX, "%s%s%s", dir, sep ? "" : "/", name);
}
```

## `path_normalize`

Lexical normalization (no filesystem access): collapse `//`, drop `.`, resolve
`..` against accumulated components. Used for the typed-path box before handing
off to navigation.

```c
// "/a/./b/../c" -> "/a/c" ;  "/a/b/../.." -> "/"
void path_normalize(char out[PATH_MAX], const char *in);
```

> Lexical `..` resolution differs from `realpath` on symlinks: `a/b/..` is
> lexically `a`, but if `b` is a symlink the *physical* parent differs. v1 uses
> lexical normalize for the input box (predictable, no I/O) and `path_canonical`
> when it actually needs the on-disk truth.

## `path_canonical`

Wraps `realpath(3)` — resolves symlinks, `.`/`..`, and returns the absolute
on-disk path. Used when entering a directory to store a clean, real `cwd`.

```c
int path_canonical(char out[PATH_MAX], const char *in) {
    return realpath(in, out) ? 0 : -1;   // errno set on failure (e.g. ENOENT)
}
```

## `path_parent` / `path_basename`

```c
// "/a/b/c" -> parent "/a/b", basename "c";  "/" -> parent "/", basename "/"
void        path_parent(char out[PATH_MAX], const char *in);
const char *path_basename(const char *in);   // returns pointer into `in`
```

`path_parent` backs the "go up / `..`" navigation; `path_basename` backs window
titles and breadcrumb display.

## Usage in navigation (ui/app.md)

```
enter dir:   path_join(tmp, app.cwd, entry->name)   // or typed path
             path_canonical(app.cwd, tmp)           // store the real, absolute path
             list_dir(...)                          // fs/dir.md

go up:       path_parent(tmp, app.cwd)
             path_canonical(app.cwd, tmp)
             list_dir(...)
```

## Testing (parallel track, M5)

Pure string/`realpath` logic — testable with no GUI:
- `path_join` with/without trailing slash, truncation at `PATH_MAX`
- `path_normalize`: `.`, `..`, `//`, leading/trailing slashes, root edge cases
- `path_canonical`: existing path, `ENOENT`, a symlink chain

## Public interface

```c
void              path_join(char out[PATH_MAX], const char *dir, const char *name);
void              path_normalize(char out[PATH_MAX], const char *in);
[[nodiscard]] int path_canonical(char out[PATH_MAX], const char *in);
void              path_parent(char out[PATH_MAX], const char *in);
const char       *path_basename(const char *in);
```
