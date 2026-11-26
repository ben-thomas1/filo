# Application state and directory views

## What a tab owns

`App` owns the tab table and shared interaction state. Each `DirectoryView` tracks its working directory, history, arena, listing, matches, cursor, vertical scroll position, sort mode and hidden-file flag. The clipboard, drag payload, undo stack, transfer job, Properties and Preview belong to the application. This allows a cut in one tab to be pasted in another. The table holds up to 12 tabs. Each tab has up to 256 history entries. [State definitions](../src/ui/app.h) · [Limits](../src/config.h)

```text
App
├── tabs[] ──► DirectoryView objects
├── view  ──► focused tab
├── other ──► peer tab in split view, or NULL
├── Clipboard / Drag / PasteJob / UndoOp[]
└── ContextMenu / ConfirmDialog / Properties / PreviewPane
```

`app_new_tab` opens the focused directory in a fresh view, inherits sort and hidden-file settings, and initializes a new history. Selecting a tab changes the focused pointer and clears transient input and drag state. The tab’s cached rows and selection remain available. Closing a background tab preserves the focused view. Closing the split peer removes the split, and closing the last tab is a no-op. [Tab lifecycle](../src/ui/app.c)

## Navigation and refresh

Entering a directory resolves its path, loads the listing, updates the editable path and pushes the canonical location onto history. Going back or forward reopens an existing history entry and changes the history position on success. Navigating from the middle of history discards the forward branch. When the history array fills, its oldest entry drops out. Sort and hidden-file changes reload the current directory without adding a history entry. [Navigation controller](../src/ui/app.c)

A normal reload rebuilds the visible rows, resets the cursor to the first item if there is one, and resets vertical scroll. `app_auto_refresh` first copies the cursor’s filename and scroll position, reloads, then tries to find that filename in the new order. Selection flags come from the new listing. The watcher follows the focused working directory. A background tab can therefore retain an older snapshot until it is refreshed. [Reload and cursor restoration](../src/ui/app.c) · [Watcher dispatch](../src/gfx/vk_context.c)

## Split view and commands

Split view uses two existing tabs. If only one exists, enabling split creates a second tab at the same directory. `view` receives commands, `other` identifies the other pane, and `focus_right` records their visual arrangement. Clicking the peer swaps the focus while preserving the pane positions. The frame code temporarily installs the peer layout and view to emit its rows, restores the focused view, then emits the shared chrome. Copy or move to the other pane snapshots selected names and the two directory paths before starting the transfer. [Split state](../src/ui/app.c) · [Split rendering and input](../src/gfx/vk_context.c)

The focused cursor and multi-selection serve different purposes. A row action can operate on all selected entries, while opening a file uses the activated row. Keyboard and mouse handlers dispatch according to context. For instance, Enter commits a typed rename, starts a recursive search from its search editor, or activates the cursor in the ordinary list. The single `typed` buffer and its caret serve path editing, file creation, rename, batch rename and recursive search. The current-directory filter has its own buffer in the view. [Input modes](../src/ui/app.h) · [Keyboard dispatch](../src/gfx/vk_context.c) · [State-transition tests](../tests/test_app.c)
