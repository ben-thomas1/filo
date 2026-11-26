# File operations, cancellation and recovery

## Filesystem primitives

The UI chooses the source, destination and collision policy. The filesystem layer returns an integer status and sets `errno` on failure. `fs_touch` creates a new file exclusively. `fs_rename` uses the OS no-replace rename operation. `fs_unique_path` tries the original name, then names such as `report copy.txt` and `report copy 2.txt`. This lookup proposes a name. Exclusive creation or rename enforces the collision check at the time of the operation. [Filesystem interface](../src/fs/ops.h) · [Implementation](../src/fs/ops.c)

Recursive copy dispatches on `lstat`. It copies regular files with a 64 KiB buffer and handles partial writes. It recreates a symbolic link using its stored target string. For a directory, it checks the resolved destination parent and its ancestors against the source device and inode before creating the top-level destination. This catches a destination inside the source even through a symlink alias. Directory contents are copied recursively, with cleanup of newly created output on failure. Special entries such as FIFOs produce `ENOTSUP`. File creation uses the source permission bits subject to the process umask. [Copy and move code](../src/fs/ops.c) · [Filesystem regression cases](../tests/test_ops.c)

A move first tries exclusive rename. An `EXDEV` result triggers copy followed by recursive removal of the source. The copy must succeed before removal starts. Cancellation observed after the copy and before source removal cleans up the copy and leaves the source in place. Source removal itself is recursive and can fail partway. Cross-filesystem moves therefore have different failure and atomicity properties from a successful single rename.

## Clipboard, drag and progress

The clipboard records a mode, source directory and up to 1,024 basenames. Drag captures a similar payload. Paste and transfer-to-peer create a `PasteJob` with its own copies of the paths and names so changing the focused tab cannot redirect the job. Only one paste job is active at a time. A detached worker resolves a destination name for each item and calls `fs_transfer`. A same-directory cut is skipped. [Job construction and worker](../src/ui/app.c)

`TransferProgress` uses atomics for the byte count and cancellation flag. A mutex protects the current path string. The copy loop increments bytes after successful writes. Progress therefore reflects bytes physically copied by this loop, and a successful same-volume rename can complete with a zero byte count. The UI samples counters and elapsed monotonic time. Esc requests cancellation. Completed items in an earlier part of the batch can remain at their destinations. On completion the UI records successful cut destinations for undo, refreshes affected views, and reports the first recorded error or cancellation. Shutdown requests cancellation and waits for the current job to finish. [Progress state](../src/fs/ops.h) · [Completion and shutdown](../src/ui/app.c)

## Rename and undo

A single rename validates a basename, performs exclusive rename and records the original and resulting paths. Batch rename snapshots the selected paths. In `find/replacement` mode it replaces the first literal occurrence per name. A pattern such as `image-###` produces a one-based, zero-padded sequence and retains the final extension. Preview checks name and path length, occupied destinations, and duplicates within the batch. Apply repeats validation. If an individual rename fails, Filo attempts to reverse earlier changes and records any changes still outstanding. [Batch planning and rollback](../src/ui/app.c)

An undo entry contains an array of original/resulting path pairs. Undo pops the most recent operation and moves each item back. If the original location is occupied, a unique alternative preserves the existing occupant. Up to 64 operations are retained in memory. A batch rename or multi-item move can occupy one undo entry. [Undo data](../src/ui/app.h) · [Application regressions](../tests/test_app.c)

## Persistent Trash

The Trash directory is selected from `FILO_TRASH_DIR`, `$XDG_DATA_HOME/filo/trash`, `$HOME/.local/share/filo/trash`, then `/tmp/filo-trash`. The confirmation stores the source directory and selected basenames independently of list row indices. For each confirmed item Filo chooses a unique Trash basename, exclusively creates its sibling metadata record, writes the original absolute path and moves the item. If the move fails, it attempts to remove that record. [Confirmation and Trash operations](../src/ui/app.c)

```text
filo/
├── trash/
│   └── report copy.txt
└── trash.info/
    └── report copy.txt     contains the original absolute path as raw bytes
```

Restore reads the record for the clicked Trash basename, validates its length and absolute path, recreates missing parent directories and chooses an available destination. After a successful move it removes the record and prunes any corresponding in-memory undo entry. The sibling record makes restoration possible after a restart. A legacy trashed item lacking its record has no stored original location for Restore to use. [Restore implementation](../src/ui/app.c)
