# Recursive search, Properties and Preview

These features all follow paths, but their results have different lifetimes. Search accumulates matches until the search is dismissed. Properties publishes counters for one or more directory walks. Preview keeps a stream or decoded thumbnail for the current file.

## Recursive search

`app_run_search` captures the focused directory, query and hidden-file setting. `search_start` starts a detached thread with two references to its state, one for the UI and one for the thread. The worker walks directories depth-first using a reusable path buffer. It tests each basename with `fuzzy_score` and appends matching absolute paths in discovery order. Directory recursion uses the dirent type, with an `lstat` fallback for an unknown type. Symlinked directories are not traversed. [Search worker](../src/fs/search.c) · [Matcher](../src/fuzzy.c)

A mutex protects the growing array and its count. `search_path` copies a result into caller storage while holding the lock, so a concurrent array growth cannot invalidate a row being drawn. Atomics publish cancellation, completion and errors. A directory that cannot be opened can leave partial results. Releasing a search requests cancellation and drops the UI reference. The final reference frees the path strings and array. Clicking a result opens its parent and selects the matching basename if it still exists. [Search API](../src/fs/search.h) · [Reveal and cancellation](../src/ui/app.c)

## Properties

`fs_collect_info` records the original path and `lstat` metadata. For symlinks it reads the link text and attempts to collect target information. `fs_format_info` turns the resulting `FileInfo` into bounded display lines, including permissions, ownership, sizes and timestamps. Directories have a separate set of fields for recursive totals. [Metadata collection and formatting](../src/fs/info.c) · [Metadata tests](../tests/test_info.c)

A directory selection creates a reference-counted `DirScan`. The worker traverses directories, counts files and subdirectories, and accumulates file sizes. Unreadable directories are skipped, so totals can be partial. The UI samples atomic counters in `app_props_tick` and regenerates the lines. When the target changes or Properties closes, the UI requests cancellation and drops its reference. Multi-selection uses a separate scan with the selected directory roots and the already known size of selected non-directories. It can update the combined byte total while the pane continues to show the last-clicked item. [Scan ownership and aggregation](../src/ui/app.c)

## Preview request lifecycle

`PreviewPane` holds the selected path, pending flag, current `FilePreview`, scroll position and a version used for GPU uploads. Opening the pane starts a persistent worker on demand. Each request disposes the previous UI result, resets scroll, advances the worker’s request version and wakes its condition variable. The worker reads outside the mutex. If a newer request arrived during decoding, it disposes of the obsolete result. Otherwise it publishes the result for `preview_take`, which transfers ownership to the UI. Closing the pane invalidates the pending request and closes its stream or frees its pixels. Final teardown stops and joins the worker. [Preview state and handoff](../src/fs/preview.c) · [UI lifecycle](../src/ui/app.c)

## Choosing and reading a representation

| Input | Reading and display |
|---|---|
| PNG or JPEG | Detect by signature. libpng decodes PNG and TurboJPEG can scale during JPEG decoding. The thumbnail preserves aspect ratio with a longest side of 192 pixels. Decoding is bounded to 16 million decoded pixels and JPEG input to 64 MiB. If decoding produces no thumbnail, the stream remains available for hex display. |
| Text | A sample of up to 4,096 bytes checks control characters and UTF-8 plausibility. Display rows are read from the retained stream, ending at a line break or 99 output bytes. Tabs become spaces. A growing index of end offsets lets the UI seek back to a previously visited row. |
| Binary | Row number maps directly to byte offset `row * 16`. The formatter reads at most 16 bytes, prints the offset in hexadecimal, groups bytes in pairs and pads the final row before its printable-ASCII column. Nonprintable bytes appear as dots. |
| Empty or unavailable | The pane displays an empty-file or unavailable message. The reader opens regular files with `O_NOFOLLOW` and checks the opened descriptor before reading. |

For binary files, moving the scrollbar computes a row from the file size, so jumping to a distant offset requires no scan of intervening bytes. Text seeks use the index built as rows are visited. Row reading and formatting happen on the UI thread after the worker hands over the open stream. The glyph atlas covers printable ASCII, which limits how non-ASCII text appears even when the sample is classified as valid UTF-8. [Readers and row formatting](../src/fs/preview.c) · [Inspector rendering](../src/ui/overlay.c) · [Application tests](../tests/test_app.c)
