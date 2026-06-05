# filo — Module Specifications

This directory holds the **low-level design spec**, one file per module. The
top-level [`DESIGN.md`](../DESIGN.md) is the high-level overview; these files are
the detailed contracts each module must satisfy. For the build/implementation
order, see [`IMPLEMENTATION-TIMELINE.md`](../IMPLEMENTATION-TIMELINE.md).

## Spec tree

```
spec/
├── README.md            ← you are here: index + cross-cutting conventions
├── memory.md            ← the ONE arena + the static App struct (read this first)
├── gfx/
│   ├── vk_context.md    ← instance, device, swapchain, sync objects, frame loop
│   ├── vk_pipeline.md   ← render pass, pipeline, descriptors, push constants, GPU memory
│   ├── renderer2d.md    ← vertex format, batched quads, draw_rect/draw_glyph
│   └── text.md          ← stb_truetype atlas, white texel, measure/draw string
├── fs/
│   ├── entry.md         ← the Entry struct + selection flag
│   ├── dir.md           ← list_dir(): opendir/readdir, two-pass build, sort
│   └── path.md          ← join / normalize / realpath
├── ui/
│   ├── listview.md      ← rows, viewport culling, hit-testing, scroll, selection
│   └── app.md           ← controller: cwd, history, navigation, the event loop
└── platform/
    └── platform.md      ← the OS-specific interface (open file, vk extensions)
```

## How to read this spec

`memory.md` first — it defines the allocation model every other module assumes.
Then `gfx/` if you are climbing the render stack (the v1 critical path), or `fs/`
if you are building the GUI-independent core in parallel (see the timeline).

## Cross-cutting conventions

These hold across every module and are not repeated in each file.

### Language & standard
- **C23**, compiled with **GCC ≥ 15** or **Clang ≥ 19** (needed for `#embed`).
- `#embed` for shaders + font; `static_assert` keyword for layout contracts;
  `[[nodiscard]]` on error-returning functions; `[[maybe_unused]]` on unused
  platform params; `bool`/`true`/`false` keywords; `= {}` empty init.
- **Not** used: `nullptr`, `constexpr`, `auto` (they hide the types this project
  exists to make visible).

### Error handling
- Return codes + `errno`. `0` / a valid pointer means success; negative or `NULL`
  means failure with `errno` set. Errors propagate up to the UI as user-facing
  messages. No `exit()` deep in a module.

### Memory (see `memory.md`)
- **One** runtime allocator: the per-directory arena (`mmap`'d, demand-paged).
- **All** session-lived state is a single `static App app;` in BSS — fixed-size
  fields, no allocator.
- Nothing is `malloc`'d after startup. Arena exhaustion crashes (acceptable v1).

### Portability (see `platform/platform.md`)
- `fs/`, `gfx/`, `ui/` are 100% portable: POSIX + GLFW + Vulkan only, **no OS
  branches**. The only `#ifdef`-free OS split is Meson picking `platform_*.c`.

### Concurrency
- Single-threaded for v1. Slow ops (large directory reads) may briefly block the
  UI. Threading is a clean v2 addition.

## Consolidated decision log (v1)

Every binding decision, in one place. Rationale lives in the relevant module
spec; this is the quick-reference of *what was chosen*.

| # | Decision | Spec |
|---|---|---|
| D1 | **One arena only** — the per-directory arena. Session state is a `static App` struct (BSS), not an arena: all session fields are bounded (`PATH_MAX`, capped history). | memory.md |
| D2 | Per-dir arena is `mmap(MAP_ANON)`, reserved generously (demand-paged: pay RAM only for touched pages). `arena_reset` = `off = 0`. | memory.md |
| D3 | Entry list is **fully loaded** per directory (no lazy/streamed reads in v1). | fs/dir.md |
| D4 | Entry array built **two-pass**: `readdir` to count → alloc `Entry[N]` → `rewinddir` → fill. Names `arena_strdup`'d. | fs/dir.md |
| D5 | `d_type` used when present; **`lstat` fallback** when `DT_UNKNOWN`. `lstat` (not `stat`) so symlinks are detected, not followed. | fs/dir.md |
| D6 | **Selection lives on the Entry** (`bool selected`) → auto-wiped on navigation with the arena. Cursor/anchor index lives in `App`. | fs/entry.md |
| D7 | **Event-driven rendering**: `glfwWaitEvents()` + a `dirty` flag. No frame is drawn unless state changed. Idle cost ≈ 0. | ui/app.md, gfx/vk_context.md |
| D8 | GPU vertex buffer is **fixed-capacity** (`MAX_VISIBLE_QUADS`), sized to the *viewport* not the directory; **never resized** on navigation. Only the fill count and draw count vary. | gfx/renderer2d.md |
| D9 | Geometry is **viewport-culled**: only on-screen rows emit quads. A 3-file dir and a 300k-file dir produce identical GPU work. | ui/listview.md |
| D10 | **Color = packed RGBA8** (`uint32_t`, `R8G8B8A8_UNORM`), auto-unpacked to `vec4` by the vertex input. Display-precision-exact, no manual unpack. | gfx/renderer2d.md |
| D11 | **Vertex = 20 bytes**: `float pos[2]; float uv[2]; uint32_t color;`. Pinned by `static_assert`. 6 verts/quad, **no index buffer**, one `vkCmdDraw`. | gfx/renderer2d.md |
| D12 | **One pipeline, one shader, one descriptor set.** Rects sample a reserved **white texel** in the glyph atlas so rects + glyphs are a single batch. | gfx/vk_pipeline.md, gfx/text.md |
| D13 | Projection passed as a **push constant** (ortho mat4, 64 B ≤ 128 B). **No UBO.** | gfx/vk_pipeline.md |
| D14 | **No depth buffer, no MSAA** (single-sample). 2D painter's order. | gfx/vk_pipeline.md |
| D15 | Present mode **FIFO** (vsync, no tearing, no busy-wait). | gfx/vk_context.md |
| D16 | **Frames in flight `N = 2`**: 2 command buffers, 2 vertex buffers, 2 image-available + 2 render-finished semaphores, 2 fences. | gfx/vk_context.md |
| D17 | Vertex ring is **`HOST_VISIBLE | HOST_COHERENT`, persistently mapped**; prefer a `DEVICE_LOCAL | HOST_VISIBLE` memory type when the device exposes one (unified memory / ReBAR). Write **forward-only** (write-combined). | gfx/vk_pipeline.md |
| D18 | Atlas is **`R8_UNORM`, device-local**, uploaded **once** via a staging buffer with `UNDEFINED → TRANSFER_DST → SHADER_READ_ONLY` transitions; staging destroyed after. | gfx/text.md |
| D19 | **Blend enabled** (`srcAlpha / 1-srcAlpha`) for glyph coverage AA. | gfx/vk_pipeline.md |
| D20 | Font + shaders **`#embed`'d** into the binary. No codegen, no runtime asset paths. ASCII glyphs baked at startup. | gfx/text.md, gfx/vk_pipeline.md |
| D21 | `platform_open_file` launches the default app via **`posix_spawn` with an argv array** (`{"open"/"xdg-open", path, NULL}`). **Never `system()`.** | platform/platform.md |
| D22 | Swapchain recreation on `VK_ERROR_OUT_OF_DATE_KHR` / resize. Render pass + pipeline survive (dynamic viewport/scissor). | gfx/vk_context.md |

### Deferred to v2 / a later efficiency pass (intentionally not in v1)

Recorded so they are not re-debated and so v1 leaves room for them:
- Instanced quads (1 struct/quad instead of 6 verts) and sub-20-byte packing
  (`i16` positions, `u16` UVs, stolen `is_glyph` bit).
- Programmable vertex pulling (instance data in an SSBO).
- Lazy/growable glyph atlas (add codepoints on first use); non-ASCII / Unicode.
- HiDPI: re-rasterizing the atlas at device-pixel size; zoom.
- Mutating filesystem ops, search/filter, live FS-watching, threading.

## Shared type reference

The canonical definitions, so the per-module specs stay consistent. Each lives in
the header noted.

```c
// memory.h
typedef struct { uint8_t *base; size_t off, cap; } Arena;

// fs/entry.h
typedef enum { ENTRY_FILE, ENTRY_DIR, ENTRY_OTHER } EntryType;
typedef struct {
    char     *name;        // points into the per-dir arena
    off_t     size;
    time_t    mtime;
    mode_t    mode;
    EntryType type;
    bool      is_symlink;  // from lstat; type reflects the link target if resolvable
    bool      selected;    // selection state — lives here, resets with the arena (D6)
} Entry;

// gfx/renderer2d.h
typedef struct {
    float    pos[2];       // window pixels
    float    uv[2];        // atlas UV, normalized 0..1
    uint32_t color;        // packed R8G8B8A8_UNORM (D10)
} Vertex;
static_assert(sizeof(Vertex)       == 20, "unexpected padding in Vertex");
static_assert(offsetof(Vertex, uv) ==  8, "uv offset must match attribute desc");

typedef struct { float mvp[16]; } PushConstants;   // ortho, pixels -> NDC (D13)
static_assert(sizeof(PushConstants) <= 128, "exceeds common maxPushConstantsSize");

// ui/app.h  — the entire session-lived state (D1)
typedef struct {
    char     cwd[PATH_MAX];
    char     typed[PATH_MAX];                 // typed-path input box
    char     history[MAX_HISTORY][PATH_MAX];  // back/forward stack
    int      history_len, history_pos;
    Entry   *entries;  size_t n_entries;      // -> per-dir arena
    size_t   scroll_px;                       // vertical scroll offset, pixels
    int      cursor;                          // keyboard cursor / shift-select anchor
    SortMode sort;
    bool     show_hidden;
    bool     dirty;                           // set by input, drives the redraw (D7)
} App;
```

Compile-time limits (one header, `config.h`):

```c
#define MAX_FRAMES_IN_FLIGHT  2        // D16
#define MAX_VISIBLE_QUADS     65536    // D8 — viewport-bounded worst case (4K screen)
#define MAX_HISTORY           256      // D1 — capped navigation history
#define ATLAS_W               1024
#define ATLAS_H               512
```
