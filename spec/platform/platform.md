# platform — the OS-specific interface

**Module:** `src/platform/platform.h` + `platform_macos.c` / `platform_linux.c`
**Decisions:** D21 (see [`spec/README.md`](../README.md))

The **only** place OS-specific code lives. `fs/`, `gfx/`, `ui/` call this
interface and never know which OS they are on. Meson selects which `.c` compiles
per host — there is no `#ifdef` outside this directory.

```
fs/  gfx/  ui/   →  100% portable (POSIX + GLFW + Vulkan, no OS branches)
platform/        →  the ONLY OS-specific code
meson.build      →  picks platform_macos.c | platform_linux.c per host
```

## Interface

```c
// src/platform/platform.h  — implemented per-OS, selected by Meson
#include <stdint.h>

[[nodiscard]] int platform_open_file(const char *path);          // launch default app (D21)
const char      **platform_vk_instance_extensions(uint32_t *n);  // extra beyond GLFW's
const char      **platform_vk_device_extensions(uint32_t *n);    // portability subset, etc.
uint32_t          platform_vk_instance_flags(void);              // portability bit (macOS) / 0
```

## What actually differs (v1)

| Concern | macOS | Linux |
|---|---|---|
| Open file with default app | `open <path>` | `xdg-open <path>` |
| VK instance extensions | `VK_KHR_portability_enumeration` | (none extra) |
| VK instance flags | `…ENUMERATE_PORTABILITY_BIT_KHR` | `0` |
| VK device extensions | `VK_KHR_portability_subset` | (none extra) |

Everything else — `opendir`/`readdir`/`stat`/`lstat`/`realpath`, sorting, the
renderer, the UI — is identical on both. The font is vendored and `#embed`'d, so
there is no per-OS font path.

## `platform_open_file` (D21)

There is no POSIX call for "open with the default app" — it is a desktop-shell
feature. Both OSes run a helper as a child process via `posix_spawn` with an
**argv array**. **Never `system()` with a concatenated string**: a filename
containing a space, quote, `;`, or `$` would be re-parsed by the shell
(breakage / injection). The argv form passes the path as one unparsed argument.

```c
// platform_macos.c
#include <spawn.h>
extern char **environ;

int platform_open_file(const char *path) {
    char *argv[] = { "open", (char *)path, NULL };       // argv array — path is one arg
    pid_t pid;
    int rc = posix_spawnp(&pid, "open", NULL, NULL, argv, environ);
    return rc == 0 ? 0 : -1;                              // do NOT wait; fire-and-forget
}
```

```c
// platform_linux.c  — identical but "xdg-open"
int platform_open_file(const char *path) {
    char *argv[] = { "xdg-open", (char *)path, NULL };
    pid_t pid;
    int rc = posix_spawnp(&pid, "xdg-open", NULL, NULL, argv, environ);
    return rc == 0 ? 0 : -1;
}
```

> The only difference between the two files for this function is the program name.
> That is the entire macOS/Linux delta for "open a file."

## The Vulkan extension functions

```c
// platform_macos.c
static const char *INST_EXTS[] = { "VK_KHR_portability_enumeration" };
static const char *DEV_EXTS[]  = { "VK_KHR_portability_subset" };

const char **platform_vk_instance_extensions(uint32_t *n) { *n = 1; return INST_EXTS; }
const char **platform_vk_device_extensions  (uint32_t *n) { *n = 1; return DEV_EXTS;  }
uint32_t     platform_vk_instance_flags(void) {
    return VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
}
```

```c
// platform_linux.c
const char **platform_vk_instance_extensions(uint32_t *n) { *n = 0; return NULL; }
const char **platform_vk_device_extensions  (uint32_t *n) { *n = 0; return NULL; }
uint32_t     platform_vk_instance_flags(void) { return 0; }
```

`gfx/vk_context.c` concatenates these onto GLFW's required extensions and ORs the
flags into `VkInstanceCreateInfo` — staying OS-agnostic
([`../gfx/vk_context.md`](../gfx/vk_context.md)).

## Meson selection (the one build branch)

```meson
sys = host_machine.system()
platform_src = (sys == 'darwin') ? 'src/platform/platform_macos.c'
                                  : 'src/platform/platform_linux.c'
```

## Future additions (same pattern)

Copy/move fast paths (`copyfile` on macOS, `copy_file_range`/`sendfile` on
Linux) and FS-watching (FSEvents/kqueue vs inotify) are v2 and follow the same
rule: declare in `platform.h`, implement per-OS, select in Meson.
