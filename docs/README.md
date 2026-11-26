# How Filo works

Filo is a C23 file manager for macOS and Linux. A tab holds a directory listing in memory. The UI thread translates GLFW input into operations on that listing, then draws the visible rows, controls, and inspectors into one Vulkan vertex batch. A directory watch wakes the app when the focused directory changes. Work that can outlast a frame, such as copying a directory or decoding a thumbnail, publishes results from a worker thread.

## Build and start

Use Clang with C23 and `#embed` support, Meson, Ninja, GLFW, a Vulkan 1.4 loader and device, `glslc`, libpng and libturbojpeg. On macOS the Vulkan device is normally supplied by MoltenVK. Meson compiles the two GLSL shaders to SPIR-V and embeds them in the executable. The font is also embedded. Most of the application builds into `filo_core`, which the tests can exercise without opening a window. [Build definition](../meson.build) · [Make targets](../Makefile)

```sh
make
./filo-debug .
meson test -C build/debug --print-errorlogs

make release
meson test -C build/release --print-errorlogs
./filo-release .
```

The debug target enables address and undefined-behavior sanitizers. Release builds enable link-time optimisation and select the local CPU on ARM and x86. Rebuild on the machine that will run the release binary.

## A trip through the application

```text
Mouse, keyboard                 Directory watch / background jobs
       │                                      │
       ▼                                      ▼
GLFW callbacks ──────────► App and DirectoryView ◄── UI thread polls results
                                  │
                                  ▼
                    tree · favourites · list · overlays
                                  │
                                  ▼
                        Batch of textured quads
                                  │
                                  ▼
                        Vulkan submit and present
```

At startup, `main` chooses the command-line directory, then falls back to `HOME` or `.` if no directory was supplied. It creates the first listing, seeds the tree at the filesystem root, loads favourites, opens the window, and uploads the font atlas. Once initialized, the app sleeps in `glfwWaitEvents` when idle. A dirty flag requests a frame after input. Pending preview, directory scan, transfer, or recursive search work switches the wait to a 50 ms timeout. The previous iteration’s busy flag allows one final frame to collect completion. [Main loop](../src/main.c) · [Event and frame dispatch](../src/gfx/vk_context.c)

For example, click a file with Preview open. The list hit-test identifies a visible row. `view_entry` resolves that row to its canonical directory entry. The callback builds an absolute path and tells Preview to follow it. Its worker reads the file and publishes a result. On a subsequent frame, the UI takes ownership of the result. Text and hex rows become glyph quads, while a decoded thumbnail occupies a reserved region of the atlas. Both use the same draw pipeline.

## Module guides

| Guide | Where to look when changing Filo |
|---|---|
| [Directory data and memory](directory-data.md) | Paths, listing lifetime, sort order, symlinks, fuzzy scores and filtered row lookup |
| [Application and views](application.md) | Tab ownership, split focus, navigation, refresh and input modes |
| [Interface and layout](interface.md) | Hit-testing, selection and drag, tree expansion, favourites storage and docked panes |
| [File operations and recovery](file-operations.md) | Copy, move, cancellation, rename, Trash metadata, restore and undo |
| [Search, Properties and Preview](inspection.md) | Worker lifetimes, partial results, metadata scans, thumbnail decoding and paged file reads |
| [Graphics](graphics.md) | Frame synchronization, vertex layout, glyphs, atlases, shaders and resize |
| [Platform integration](platform.md) | Directory notifications, OS launchers and Vulkan portability extensions |

The implementation is the source of truth. When changing a module, update its guide alongside the code, especially when the change affects ownership, persistence or the behavior of a background job.
