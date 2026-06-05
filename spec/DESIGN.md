# filo — Design Document

A desktop GUI file browser written in C (C23), built from first principles for
learning. Portable across macOS and Linux. Rendered with GLFW + Vulkan, text via
stb_truetype, built with Meson.

This file is the **high-level overview**. Detailed, per-module contracts (with
code) live in [`spec/`](spec/README.md); the build/implementation order lives in
[`IMPLEMENTATION-TIMELINE.md`](IMPLEMENTATION-TIMELINE.md).

---

## 1. Goals & constraints

| Constraint | Decision |
|---|---|
| **Purpose** | Learn/explore — optimize for clarity, touching real primitives, and (deliberately) for extreme efficiency / minimal footprint as an exercise. |
| **Interface** | Desktop GUI (windowed). |
| **Language** | C (C23). GCC ≥ 15 / Clang ≥ 19 (`#embed`). |
| **Windowing/input** | GLFW. |
| **Rendering** | Vulkan (via MoltenVK on macOS). |
| **Text** | stb_truetype (single-header, vendored). |
| **Build system** | Meson. |
| **Portability** | macOS **and** Linux. OS-specific code isolated in `platform/`; no `#ifdef` soup. |
| **Memory** | One `mmap`'d per-directory arena + a single static session struct. No `malloc` after startup. |
| **Concurrency** | Single-threaded for v1. |

A file browser is text-heavy, widget-heavy, and 2D — exactly what Vulkan provides
*nothing* for out of the box. We are building **two things**: a small 2D UI
engine on top of Vulkan (~80% of the effort), and the file browser itself
(~20%). That is accepted on purpose — the point is to learn the full stack.

---

## 2. Architecture (layers)

A **portable C core** under a **thin GUI shell**. The filesystem logic does not
know or care what draws it.

```
┌──────────────────────────────────────────────┐
│  File browser (cwd, selection, history…)      │  ← ui/app      (~20%)
├──────────────────────────────────────────────┤
│  Immediate-mode UI (rows, scroll, hit-test)   │  ← ui/listview
├──────────────────────────────────────────────┤
│  Text renderer (glyph atlas → textured quads) │  ← gfx/text
├──────────────────────────────────────────────┤
│  2D quad renderer (draw_rect / draw_glyph)    │  ← gfx/renderer2d
├──────────────────────────────────────────────┤
│  Vulkan backend (the boilerplate wall)        │  ← gfx/vk_context + gfx/vk_pipeline
├──────────────────────────────────────────────┤
│  GLFW (window, input, events, resize)         │
├──────────────────────────────────────────────┤
│  Filesystem core (POSIX syscalls)             │  ← fs/  (portable, unit-testable)
└──────────────────────────────────────────────┘
        platform/  →  the only OS-specific code, selected by Meson
```

---

## 3. Module responsibilities

Each links to its detailed spec.

| Module | Responsibility |
|---|---|
| [`memory`](spec/memory.md) | The one arena (`mmap`, demand-paged, reset on nav) + the static `App` session struct. The allocation contract everything assumes. |
| [`gfx/vk_context`](spec/gfx/vk_context.md) | Instance, device, swapchain (+ recreation), sync objects, the event-driven frame loop. |
| [`gfx/vk_pipeline`](spec/gfx/vk_pipeline.md) | Render pass, the single pipeline, descriptors, push constants, **all GPU memory** (vertex ring + atlas). |
| [`gfx/renderer2d`](spec/gfx/renderer2d.md) | Batched quads: `draw_rect` / `draw_glyph` → one buffer, one draw call. Vertex format, projection. |
| [`gfx/text`](spec/gfx/text.md) | stb_truetype glyph atlas (incl. the white texel), string measure/draw. |
| [`fs/entry`](spec/fs/entry.md) | The `Entry` struct (+ per-entry selection flag). |
| [`fs/dir`](spec/fs/dir.md) | `list_dir()` — opendir/readdir, two-pass build, `lstat` fallback, sort. |
| [`fs/path`](spec/fs/path.md) | join / normalize / realpath / parent / basename. |
| [`ui/listview`](spec/ui/listview.md) | Rows, viewport culling, hit-testing, scroll, selection. |
| [`ui/app`](spec/ui/app.md) | Controller: cwd, history, navigation, input mapping, the event loop. |
| [`platform`](spec/platform/platform.md) | Open-with-default-app, Vulkan portability extensions/flags. The only OS split. |

---

## 4. Feature set

A file browser is four verbs: **Navigate, Display, Select, Operate.**

### v1 scope (read-only — confirmed)

- **Navigate** — enter a dir, go up (`..`), back/forward history, jump to a typed
  path, home.
- **Display** — rows of name + size + mtime + type; sort (name/size/date); toggle
  hidden files; scroll.
- **Select** — single + multi selection (mouse and keyboard).
- **Open** — launch the default app for a file (`open` / `xdg-open`).

Read-only means **no risk** while learning the graphics stack.

### v2 and beyond (deferred)

- **Operate (mutating):** copy / cut / paste, rename, delete, mkdir, new file.
- **Search/filter**, recursive search.
- **Live updates** (FSEvents/kqueue / inotify).
- **Threading** for slow reads/copies; progress + error dialogs.
- **Render efficiency pass:** instanced quads + sub-20-byte packing, programmable
  vertex pulling, lazy/Unicode glyph atlas, HiDPI re-rasterization + zoom.

---

## 5. Key design decisions (summary)

The full, numbered decision log (D1–D22) with rationale lives in
[`spec/README.md`](spec/README.md). The headlines:

1. **One arena, one static struct.** The per-directory arena (`mmap`,
   demand-paged) is the only runtime allocator; all session state is a fixed-size
   `static App`. Navigation = arena reset + refill.
2. **Event-driven rendering.** `glfwWaitEvents` + a dirty flag — no frame drawn
   unless state changed. Idle cost ≈ 0.
3. **Viewport-bounded GPU work.** Only visible rows emit quads into a
   fixed-capacity, persistently-mapped vertex buffer that is never resized; a
   3-file and a 300k-file directory cost the same on the GPU.
4. **One pipeline, one batch.** Colored rects and textured glyphs share one
   shader and one bound atlas (rects sample a reserved white texel). Packed RGBA8
   vertex color; projection via push constant; no depth, no MSAA, no UBO.
5. **Portability via build, not preprocessor.** Meson selects `platform_*.c`; no
   `#ifdef` outside `platform/`.
6. **Self-contained binary.** Shaders (SPIR-V) and the font are `#embed`'d — no
   codegen step, no runtime asset paths.
7. **Validation layers in debug** — the highest-leverage aid for the Vulkan climb.

---

## 6. Project layout

```
filo/
├── DESIGN.md                    this file (high-level)
├── IMPLEMENTATION-TIMELINE.md   build order + milestones
├── meson.build
├── spec/                        detailed per-module specs (see spec/README.md)
├── src/
│   ├── main.c
│   ├── memory.{c,h}
│   ├── config.h                 compile-time limits (MAX_VISIBLE_QUADS, …)
│   ├── gfx/
│   │   ├── vk_context.{c,h}
│   │   ├── vk_pipeline.{c,h}
│   │   ├── renderer2d.{c,h}
│   │   └── text.{c,h}
│   ├── fs/
│   │   ├── entry.h
│   │   ├── dir.{c,h}
│   │   └── path.{c,h}
│   ├── ui/
│   │   ├── listview.{c,h}
│   │   └── app.{c,h}
│   └── platform/
│       ├── platform.h
│       ├── platform_macos.c
│       └── platform_linux.c
├── shaders/
│   ├── quad.vert                → glslc → SPIR-V → #embed
│   └── quad.frag
└── third_party/
    ├── stb_truetype.h
    └── font.ttf                 vendored, #embed'd
```

---

## 7. Build system (Meson)

### Dependencies

- **Vulkan SDK** — MoltenVK (macOS), `glslc`, validation layers (debug).
- **GLFW** — `brew install glfw` / distro package.
- **stb_truetype.h** + **a `.ttf`** — vendored in `third_party/`, `#embed`'d.
- **C23 toolchain** — GCC ≥ 15 / Clang ≥ 19 (`#embed`). On macOS, if Apple Clang
  rejects C23/`#embed`, use `brew install llvm` and point Meson at it
  (`CC=$(brew --prefix llvm)/bin/clang meson setup …`).

### meson.build sketch

`warning_level=2` (`-Wall -Wextra`, no `-Wpedantic`: vendored `stb_truetype.h`
is not pedantic-clean). There is **no codegen step** — `#embed` reads bytes
directly; the `.spv` files just need to exist before `vk_pipeline.c` compiles.

```meson
project('filo', 'c', default_options: ['c_std=c23', 'warning_level=2'])

glfw = dependency('glfw3')
vk   = dependency('vulkan')
m    = meson.get_compiler('c').find_library('m', required: false)

sys = host_machine.system()
platform_src = (sys == 'darwin') ? 'src/platform/platform_macos.c'
                                  : 'src/platform/platform_linux.c'

glslc = find_program('glslc')
spvs = []
foreach s : ['quad.vert', 'quad.frag']
  spvs += custom_target(s + '.spv',
    input: 'shaders' / s, output: s + '.spv',
    command: [glslc, '@INPUT@', '-o', '@OUTPUT@'])
endforeach

executable('filo',
  ['src/main.c', 'src/memory.c',
   'src/gfx/vk_context.c', 'src/gfx/vk_pipeline.c',
   'src/gfx/renderer2d.c', 'src/gfx/text.c',
   'src/fs/dir.c', 'src/fs/path.c',
   'src/ui/listview.c', 'src/ui/app.c', platform_src, spvs],
  c_args: ['--embed-dir=' + meson.current_build_dir(),
           '--embed-dir=' + meson.current_source_dir() / 'third_party'],
  include_directories: include_directories('src', 'third_party'),
  dependencies: [glfw, vk, m])
```

---

## 8. Glossary

- **MoltenVK** — a translation layer implementing Vulkan on Apple's Metal.
- **SPIR-V** — the compiled bytecode Vulkan consumes for shaders (from GLSL via
  `glslc`).
- **Glyph atlas** — one texture holding all rasterized glyphs; text is drawn as
  textured quads sampling sub-rectangles of it.
- **Arena allocator** — a single large allocation handed out incrementally and
  freed all at once.
- **Immediate-mode UI** — widgets re-described every frame rather than retained.
- **Frames in flight** — the small number of frames the CPU may prepare ahead of
  the GPU; each needs its own command buffer, vertex buffer, and sync objects.
- **Demand paging** — `mmap`'d memory backed by physical RAM only for pages
  actually touched.
