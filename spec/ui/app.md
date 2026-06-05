# ui/app — controller, navigation, the event loop

**Module:** `src/ui/app.{c,h}`
**Decisions:** D1, D7 (see [`spec/README.md`](../README.md))

The application controller. Holds **all session-lived state** (the single
`static App`, D1), owns navigation/history, translates GLFW input into state
changes, and drives the event-driven render loop (D7).

## State (D1)

The entire session lifetime in one struct — fixed-size fields, no allocator
([`memory.md`](../memory.md)).

```c
// ui/app.h
typedef struct {
    // navigation
    char     cwd[PATH_MAX];
    char     typed[PATH_MAX];                 // typed-path input box (focused or not)
    bool     typing;
    char     history[MAX_HISTORY][PATH_MAX];  // back/forward stack
    int      history_len;                     // number of valid entries
    int      history_pos;                     // current index into history

    // current listing (-> per-dir arena; refreshed by every navigation)
    Entry   *entries;  size_t n_entries;

    // view + selection
    size_t   scroll_px;
    int      cursor;                          // keyboard cursor / shift anchor; -1 = none
    SortMode sort;
    bool     show_hidden;

    // render
    bool     dirty;                           // set by any state change (D7)
} App;

extern App app;       // the one instance, defined in app.c as `App app;` (BSS)
```

## The event loop (D7)

The program sleeps between interactions. Input callbacks mutate `app` and set
`app.dirty`; the loop renders only when dirty.

```c
// main.c
int main(void) {
    Arena per_dir = arena_create(PER_DIR_BYTES);
    VkContext  vk;  vk_context_init(&vk, 1024, 768, "filo");
    VkPipeline pl;  vk_pipeline_init(&pl, &vk);
    Font font;      font_build(&font, 16.0f);  font_upload(&font, &vk, pl.atlas);

    app_init(&app, &per_dir, "/");             // sets cwd, first list_dir, dirty=true
    install_glfw_callbacks(&vk.window);        // key/mouse/scroll/resize -> app + dirty

    while (!glfwWindowShouldClose(vk.window)) {
        glfwWaitEvents();                      // blocks at ~0% CPU until input/resize
        if (app.dirty) { render_frame(&vk); app.dirty = false; }
    }

    vkDeviceWaitIdle(vk.device);
    vk_pipeline_destroy(&pl, &vk);
    vk_context_destroy(&vk);
    arena_destroy(&per_dir);
    return 0;
}
```

> `glfwWaitEvents` is what realizes D7. A future animation (e.g. smooth scroll)
> would switch to `glfwWaitEventsTimeout` while an animation is active, then back.

## Navigation

All navigation funnels through `app_set_cwd`, which canonicalizes the path,
reloads the listing (arena reset + `list_dir`), and resets the view.

```c
static int app_set_cwd(App *a, Arena *arena, const char *path) {
    char real[PATH_MAX];
    if (path_canonical(real, path) != 0) return -1;        // ENOENT etc. -> caller shows error
    if (list_dir(arena, real, a->sort, a->show_hidden, &a->entries, &a->n_entries) != 0)
        return -1;
    memcpy(a->cwd, real, sizeof real);
    a->scroll_px = 0; a->cursor = a->n_entries ? 0 : -1;   // reset view
    a->dirty = true;
    return 0;
}

void app_enter_dir(App *a, const char *name) {             // double-click / Enter on a dir
    char joined[PATH_MAX]; path_join(joined, a->cwd, name);
    char prev[PATH_MAX];   memcpy(prev, a->cwd, sizeof prev);
    if (app_set_cwd(a, g_arena, joined) == 0) history_push(a, prev);
}

void app_go_up(App *a) {                                   // Backspace / ".."
    char parent[PATH_MAX]; path_parent(parent, a->cwd);
    char prev[PATH_MAX];   memcpy(prev, a->cwd, sizeof prev);
    if (app_set_cwd(a, g_arena, parent) == 0) history_push(a, prev);
}

void app_go_typed(App *a) {                                // Enter in the typed-path box
    char norm[PATH_MAX]; path_normalize(norm, a->typed);
    char prev[PATH_MAX]; memcpy(prev, a->cwd, sizeof prev);
    if (app_set_cwd(a, g_arena, norm) == 0) history_push(a, prev);
    // else: keep cwd, surface errno to the user (status line)
}
```

> `g_arena` is the single per-dir arena passed at init; shown as a module-static
> pointer for brevity. The arena reset inside `list_dir` is what frees the old
> listing (memory.md) — note `prev` is copied to a stack buffer *before* the
> reset, never held as an arena pointer.

## History (back / forward)

A bounded stack of absolute paths in `App` (no allocator, D1). Going back/forward
navigates without pushing new history.

```c
static void history_push(App *a, const char *path) {
    if (a->history_len == MAX_HISTORY) {                   // drop oldest (shift down)
        memmove(a->history[0], a->history[1], (MAX_HISTORY-1)*PATH_MAX);
        a->history_len--;
    }
    a->history_pos = a->history_len;
    memcpy(a->history[a->history_pos], path, PATH_MAX);
    a->history_len++;
}

void app_back(App *a) {
    if (a->history_pos <= 0) return;
    app_set_cwd(a, g_arena, a->history[--a->history_pos]); // no history_push
}
void app_forward(App *a) {
    if (a->history_pos + 1 >= a->history_len) return;
    app_set_cwd(a, g_arena, a->history[++a->history_pos]);
}
```

> Back/forward semantics are kept simple for v1 (a linear stack with a cursor).
> Branch-on-new-navigation truncation is a small refinement that can come later.

## Input mapping (GLFW callbacks → state, then `dirty`)

Callbacks are thin: translate the event, mutate `app`, set `app.dirty`. They do
**not** render (the loop does).

| Event | Action |
|---|---|
| Wheel | `listview_scroll` |
| Left click | `listview_click` (with shift/ctrl mods) |
| Double click / Enter | `listview_activate(cursor)` |
| Up / Down | move `cursor`, keep it on-screen (adjust `scroll_px`) |
| Backspace | `app_go_up` |
| Alt+Left / Alt+Right | `app_back` / `app_forward` |
| `h` | toggle `show_hidden`, re-`list_dir` |
| `1`/`2`/`3` (or a menu later) | set `sort`, re-sort in place |
| Resize | `recreate_swapchain`; `dirty = true` (vk_context.md) |

Every handler ends by setting `app.dirty = true` so the sleeping loop wakes and
redraws exactly once.

## Public interface

```c
[[nodiscard]] int app_init(App *a, Arena *per_dir, const char *start);
void app_enter_dir(App *a, const char *name);
void app_go_up(App *a);
void app_go_typed(App *a);
void app_back(App *a);
void app_forward(App *a);
void app_set_sort(App *a, SortMode s);
void app_toggle_hidden(App *a);
```
