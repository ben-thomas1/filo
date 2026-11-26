# Interface layout and input

## One coordinate system for drawing and hit-testing

GLFW reports cursor positions in window coordinates. The callbacks scale them by the ratio of framebuffer to window dimensions before using `listview_hit`, tree hit-testing or overlay rectangles. This matters on high-DPI screens. `apply_list_layout` derives a `ListLayout` from the swapchain extent and current pane state. It reserves space for the toolbar, path, tabs and status bar, the 300-pixel sidebar, and the right-hand dock. In split view each list gets its own horizontal bounds. [Callback and layout code](../src/gfx/vk_context.c) · [Layout fields](../src/ui/listview.h)

The list computes its first visible row from scroll offset divided by row height and emits only a viewport-sized range. Hit-testing performs the inverse calculation and rejects coordinates outside the list rectangle. Both paths resolve the resulting row through `view_entry`. A plain click selects one entry. Ctrl-click toggles it, and Shift-click selects the range between it and the cursor. A press on an already selected row delays collapsing the selection until release, so a multi-item drag can start from that row. [List rendering and selection](../src/ui/listview.c) · [Hit-test regressions](../tests/test_listview.c)

Tab labels, close hit areas and the add-tab control share the strip width calculation. The close action receives the clicked index directly, which preserves focus when closing a background tab. Breadcrumbs likewise use the same component widths for painting and clicking. An ancestor opens its prefix, while the leaf or Edit control enters path input. [Tab strip and breadcrumbs](../src/ui/listview.c)

## Sidebar

The tree has its own heap-allocated hierarchy. Expanding a node enumerates its children, uses `lstat` to retain directories, sorts names with `strcmp`, and caches the resulting child array. Collapsing a branch hides its descendants while retaining the cache. A tree refresh collects expanded paths, rebuilds the hierarchy and reopens the reachable paths. Drawing and target lookup traverse expanded nodes in display order. The attached directory listing and the tree therefore have separate lifetimes and refresh paths. [Tree implementation](../src/ui/tree.c) · [Tree tests](../tests/test_tree.c)

Favourites occupy the band above the tree. Each record has a display name and path. Adding a duplicate path is a no-op, and the array holds up to 64 favourites. If the configuration file cannot be opened, Filo seeds Home when available, Root and Trash. A save rewrites a text file named `favourites` containing one tab-separated name/path pair per line. The configuration directory comes from the first available setting below. [Persistence and hit-testing](../src/ui/favourites.c) · [Persistence tests](../tests/test_favourites.c)

1. `FILO_CONFIG_DIR`
2. `$XDG_CONFIG_HOME/filo`
3. `$HOME/.config/filo`
4. `/tmp/filo-config`

## Overlays and independent inspectors

`overlay_open_menu` records the hit row and constructs actions from that context. A delete confirmation takes its own snapshot before the user approves it. Menus and confirmations consume clicks before the list. Search and batch rename have dedicated input modes and result views. Drag state progresses from a pending press to an active payload after pointer movement crosses the threshold. Release chooses the drop destination. [Overlay dispatch](../src/ui/overlay.c) · [Mouse and drag callbacks](../src/gfx/vk_context.c)

Properties and Preview are independently closable inspectors. Either can occupy the right dock alone. When both are open, Properties occupies the upper portion and Preview the lower half. The same rectangles govern content, Close buttons and scroll routing. The Properties scroll range depends on wrapped metadata lines. Preview has its own first row and horizontal offset. Shift-wheel scrolls horizontally, and clicking the binary scrollbar jumps proportionally through the file. A dock click is consumed before it can activate a file underneath. [Dock layout and interactions](../src/ui/overlay.c) · [Data behind the panes](inspection.md)
