# ui/listview — rows, culling, hit-testing, scroll, selection

**Module:** `src/ui/listview.{c,h}`
**Decisions:** D8, D9 (see [`spec/README.md`](../README.md))

The immediate-mode list widget. Each frame it re-describes the visible rows as
quads via `renderer2d`, and maps input coordinates back to entry indices. It is
the bridge between `App` state ([`app.md`](app.md)) and the renderer
([`../gfx/renderer2d.md`](../gfx/renderer2d.md)).

## Layout model

Fixed row height; columns measured with `text_measure`. Coordinates are window
pixels, y-down.

```c
// ui/listview.h
typedef struct {
    float row_h;          // = font.px + vertical padding
    float x_name;         // column origins (pixels)
    float x_size;
    float x_date;
    float top;            // y of the first row's content area (below any header)
} ListLayout;
```

## The culling rule (D9) — viewport-bounded work

Only rows intersecting the viewport are emitted. The number of emitted rows is
bounded by the window height, **independent of `n_entries`** — a 3-file dir and a
300k-file dir produce the same GPU work. This is what makes the fixed-capacity
vertex buffer (D8) correct.

```c
void listview_emit(Batch *b, App *app) {
    ListLayout L = layout_for(app);
    size_t first = (size_t)(app->scroll_px / L.row_h);
    size_t visible = (size_t)(viewport_h() / L.row_h) + 2;        // +2 overscan
    size_t last = min(first + visible, app->n_entries);

    for (size_t i = first; i < last; i++) {
        Entry *e = &app->entries[i];
        float y = L.top + (float)i * L.row_h - app->scroll_px;    // virtual -> screen

        if (e->selected)                                          // selection highlight (D6)
            r2d_draw_rect(b, 0, y, viewport_w(), L.row_h, COL_SELECT);
        else if ((size_t)app->cursor == i)                       // keyboard cursor
            r2d_draw_rect(b, 0, y, viewport_w(), L.row_h, COL_CURSOR);

        float baseline = y + font.ascent;
        uint32_t col = (e->type == ENTRY_DIR) ? COL_DIR : COL_FILE;
        text_draw(b, &font, L.x_name, baseline, e->name, col);
        text_draw(b, &font, L.x_size, baseline, fmt_size(e->size), COL_DIM);
        text_draw(b, &font, L.x_date, baseline, fmt_date(e->mtime), COL_DIM);
    }
}
```

> `fmt_size` / `fmt_date` format into small static/stack buffers (e.g. `"4.2K"`,
> `"2026-06-03"`); no allocation (memory.md).

## Hit-testing (input → entry index)

The inverse of layout: turn a mouse y into an index, accounting for scroll.

```c
// returns index, or -1 if the click is outside the list area
ptrdiff_t listview_hit(const App *app, double mx, double my) {
    ListLayout L = layout_for(app);
    if (my < L.top) return -1;
    size_t i = (size_t)((my - L.top + app->scroll_px) / L.row_h);
    return (i < app->n_entries) ? (ptrdiff_t)i : -1;
}
```

## Scroll

`app.scroll_px` is the single source of truth (pixels, virtual space). Clamped to
content height; mutated by wheel / keyboard, then `app.dirty = true`.

```c
void listview_scroll(App *app, double dy_px) {
    ListLayout L = layout_for(app);
    float content = (float)app->n_entries * L.row_h;
    float max = fmaxf(0.0f, content - viewport_h());
    app->scroll_px = (size_t)clampf((float)app->scroll_px - dy_px, 0.0f, max);
    app->dirty = true;                                  // D7: only redraw on change
}
```

The scrollbar geometry (thumb size/position) derives from `scroll_px`,
`n_entries * row_h`, and `viewport_h()` — drawn as two `r2d_draw_rect`s.

## Selection (D6)

```c
void listview_click(App *app, double mx, double my, bool shift, bool ctrl) {
    ptrdiff_t i = listview_hit(app, mx, my);
    if (i < 0) return;

    if (ctrl) {                                         // toggle one
        app->entries[i].selected ^= true;
    } else if (shift && app->cursor >= 0) {             // range from anchor
        clear_selection(app);
        for (size_t k = min(i, app->cursor); k <= max(i, app->cursor); k++)
            app->entries[k].selected = true;
    } else {                                            // single
        clear_selection(app);
        app->entries[i].selected = true;
    }
    app->cursor = (int)i;                               // anchor for next shift-click
    app->dirty = true;
}
```

`clear_selection` walks `app->entries` resetting the flag — cheap, and on
navigation it is unnecessary anyway (the arena reset wipes everything, D6).

## Activation

Double-click or Enter on the cursor row activates it: a directory navigates
([`app.md`](app.md)), a file opens via the platform
([`../platform/platform.md`](../platform/platform.md)).

```c
void listview_activate(App *app, size_t i) {
    Entry *e = &app->entries[i];
    if (e->type == ENTRY_DIR) app_enter_dir(app, e->name);   // app.md
    else                      platform_open_file(/* cwd + name */);
}
```

## Public interface

```c
void      listview_emit    (Batch *b, App *app);                    // per-frame draw
ptrdiff_t listview_hit     (const App *app, double mx, double my);  // coords -> index
void      listview_scroll  (App *app, double dy_px);
void      listview_click   (App *app, double mx, double my, bool shift, bool ctrl);
void      listview_activate(App *app, size_t i);
```
