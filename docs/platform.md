# Platform integration

Meson links one platform implementation into the core. Darwin uses the macOS source file. Linux uses the inotify implementation. Both expose the same interface for opening a file, launching a terminal, supplying additional Vulkan extensions and watching one directory. [Platform API](../src/platform/platform.h) · [Build selection](../meson.build)

| Operation | macOS | Linux |
|---|---|---|
| Open a file | Spawn `open` with the path as an argument. | Spawn `xdg-open` with the path as an argument. |
| Open a terminal | Spawn `/usr/bin/open -a Terminal` with the directory path. | Set the child working directory with a spawn file action. Try `$TERMINAL`, then `x-terminal-emulator`, `gnome-terminal`, `konsole` and `xterm` while lookup returns `ENOENT`. |
| Vulkan portability | Add `VK_KHR_portability_enumeration` and the instance enumeration flag. Request `VK_KHR_portability_subset` on the device. | Supply zero extra platform extensions and flags. GLFW supplies the window-system instance extensions. |
| Watch a directory | Open it with `O_EVTONLY` and register a vnode filter with kqueue for write, delete and rename events. | Create a nonblocking inotify descriptor and subscribe to create, delete, modify and move events. |

The launcher functions return the spawn result. A successful return means the helper process started. Linux treats `$TERMINAL` as the name or path of an executable and passes it directly to `posix_spawnp`. [macOS implementation](../src/platform/platform_macos.c) · [Linux implementation](../src/platform/platform_linux.c)

## From OS notification to UI refresh

The context owns one watcher for the focused view’s canonical path. `watch_poll` detects a changed path, stops and joins the old thread, closes its handles and starts a watch on the new directory. Inside the thread, `platform_dirwatch_wait` blocks until the backend reports activity or a stop request. On activity the thread sets an atomic changed flag and calls `glfwPostEmptyEvent` to wake the window loop. The UI thread consumes the flag and runs `app_auto_refresh`. Multiple filesystem events can feed one listing reload. The worker never writes to the tab’s listing or arena. [Watcher integration](../src/gfx/vk_context.c) · [Refresh behavior](application.md)

Both backends include a stop pipe. On macOS the read end is registered with kqueue alongside the vnode descriptor. On Linux `poll` waits on the read end and the inotify descriptor, checks the stop event first, and consumes a buffer of notifications on the nonblocking descriptor. Writing to the pipe wakes a thread that would otherwise wait indefinitely. The caller joins the thread before closing the descriptors, both when switching directories and on application shutdown. [Backend lifecycle test](../tests/test_watch.c)

The watch covers the focused directory. A recursive search has its own traversal, and directory totals in Properties have their own scan jobs. Those operations publish results through the UI polling cycle described in the [inspection guide](inspection.md).
