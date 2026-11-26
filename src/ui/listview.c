#include "ui/listview.h"

#include "fs/path.h"

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

enum {
    COL_ROW_A = 0xff242424u,
    COL_ROW_B = 0xff2b2b2bu,
    COL_DIR_BAR = 0xff49a078u,
    COL_SELECT = 0x663f8cffu,
    COL_CURSOR = 0xff4a4a4au,
    COL_HEADER = 0xff1b1b1bu,
    COL_STATUS = 0xff1b1b1bu,
    COL_INPUT = 0xff333333u,
    COL_BUTTON = 0xff303030u,
    COL_BUTTON_ACTIVE = 0xff3d4f45u,
    COL_BUTTON_DISABLED = 0xff262626u,
    COL_TEXT = 0xffe7e0d0u,
    COL_DIR_TEXT = 0xffa8e6c1u,
    COL_DIM = 0xff9a9a9au,
    COL_ERROR = 0xffb7a0ffu,
    COL_HOVER = 0x22ffffffu,
};

typedef struct {
    ListButton action;
    float x;
    float w;
    const char *label;
} ToolbarButton;

static const ToolbarButton BUTTONS[] = {
    { LIST_BUTTON_BACK, 12.0f, 92.0f, "Back" },
    { LIST_BUTTON_FORWARD, 112.0f, 86.0f, "Fwd" },
    { LIST_BUTTON_UP, 206.0f, 64.0f, "Up" },
    { LIST_BUTTON_HOME, 278.0f, 100.0f, "Home" },
    { LIST_BUTTON_REFRESH, 386.0f, 128.0f, "Refresh" },
    { LIST_BUTTON_HIDDEN, 522.0f, 118.0f, "Hidden" },
    { LIST_BUTTON_SEARCH, 650.0f, 110.0f, "Search" },
    { LIST_BUTTON_DELETE, 768.0f, 110.0f, "Delete" },
};

enum {
    TOOLBAR_Y = 10,
    TOOLBAR_H = 42,
    PATH_Y = 62,
    PATH_H = 40,
    TAB_Y = 110,
    TAB_H = 34,
    TAB_GAP = 2,
    TAB_CLOSE_W = 30,
};

static ListLayout g_layout = {
    .row_h = 24.0f,
    .x_name = 12.0f,
    .x_size = 360.0f,
    .x_date = 480.0f,
    .top = 0.0f,
    .viewport_w = 640.0f,
    .viewport_h = 480.0f,
};

static float clampf(float v, float lo, float hi) {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

static size_t min_size(size_t a, size_t b) {
    return a < b ? a : b;
}

static size_t max_size(size_t a, size_t b) {
    return a > b ? a : b;
}

static void clear_selection(App *app) {
    for (size_t i = 0; i < app->view->n_entries; i++) {
        view_entry(app->view, i)->selected = false;
    }
}

static void keep_cursor_visible(App *app) {
    if (!app || app->view->cursor < 0 || g_layout.row_h <= 0.0f) {
        return;
    }

    float y0 = (float)app->view->cursor * g_layout.row_h;
    float y1 = y0 + g_layout.row_h;
    float top = (float)app->view->scroll_px;
    float bottom = top + g_layout.viewport_h;

    if (y0 < top) {
        app->view->scroll_px = (size_t)y0;
    } else if (y1 > bottom) {
        float next = y1 - g_layout.viewport_h;
        app->view->scroll_px = next > 0.0f ? (size_t)next : 0;
    }
}

void listview_set_layout(ListLayout layout) {
    if (layout.row_h > 0.0f) {
        g_layout = layout;
    }
}

ListLayout listview_layout(void) {
    return g_layout;
}

void listview_emit(Batch *b, App *app) {
    if (!b || !app || g_layout.row_h <= 0.0f) {
        return;
    }

    size_t first = (size_t)((float)app->view->scroll_px / g_layout.row_h);
    size_t visible = (size_t)(g_layout.viewport_h / g_layout.row_h) + 2;
    size_t last = min_size(first + visible, app->view->n_entries);

    bool overlay_up = app->menu.open || app->confirm.open;
    ptrdiff_t hover = overlay_up ? -1 : listview_hit(app, app->mouse_x, app->mouse_y);

    float bx = g_layout.x0;
    float right = g_layout.right ? g_layout.right : g_layout.viewport_w - g_layout.dock_w;
    float bw = right - bx;
    if (bw < 0.0f) {
        bw = 0.0f;
    }

    r2d_draw_rect(b, bx, g_layout.top, bw, g_layout.viewport_h, COL_ROW_A);

    for (size_t i = first; i < last; i++) {
        float y = g_layout.top + (float)i * g_layout.row_h - (float)app->view->scroll_px;
        r2d_draw_rect(b, bx, y, bw, g_layout.row_h,
                      (i & 1u) ? COL_ROW_B : COL_ROW_A);
        if (view_entry(app->view, i)->type == ENTRY_DIR) {
            r2d_draw_rect(b, bx, y, 4.0f, g_layout.row_h, COL_DIR_BAR);
        }
        if (view_entry(app->view, i)->selected) {
            r2d_draw_rect(b, bx, y, bw, g_layout.row_h, COL_SELECT);
        } else if (app->view->cursor >= 0 && (size_t)app->view->cursor == i) {
            r2d_draw_rect(b, bx, y, bw, g_layout.row_h, COL_CURSOR);
        }
        if (hover == (ptrdiff_t)i) {
            bool drop = app->drag.active && view_entry(app->view, i)->type == ENTRY_DIR;
            r2d_draw_rect(b, bx, y, bw, g_layout.row_h,
                          drop ? COL_SELECT : COL_HOVER);
        }
    }
}

static void fmt_size(char out[32], off_t size) {
    if (size < 1024) {
        snprintf(out, 32, "%lld B", (long long)size);
    } else if (size < 1024 * 1024) {
        snprintf(out, 32, "%.1f K", (double)size / 1024.0);
    } else if (size < 1024 * 1024 * 1024) {
        snprintf(out, 32, "%.1f M", (double)size / (1024.0 * 1024.0));
    } else {
        snprintf(out, 32, "%.1f G", (double)size / (1024.0 * 1024.0 * 1024.0));
    }
}

static const char *type_label(EntryType type) {
    switch (type) {
    case ENTRY_DIR:
        return "dir";
    case ENTRY_FILE:
        return "file";
    case ENTRY_OTHER:
        return "other";
    }
    return "other";
}

static void fmt_date(char out[32], time_t t) {
    struct tm tm = {};
    if (localtime_r(&t, &tm)) {
        strftime(out, 32, "%Y-%m-%d %H:%M", &tm);
    } else {
        snprintf(out, 32, "-");
    }
}

static bool button_enabled(const App *app, ListButton action) {
    if (!app) {
        return false;
    }

    switch (action) {
    case LIST_BUTTON_BACK:
        return app->view->history_pos > 0;
    case LIST_BUTTON_FORWARD:
        return app->view->history_pos + 1 < app->view->history_len;
    case LIST_BUTTON_NONE:
        return false;
    case LIST_BUTTON_UP:
    case LIST_BUTTON_HOME:
    case LIST_BUTTON_REFRESH:
    case LIST_BUTTON_HIDDEN:
    case LIST_BUTTON_SEARCH:
        return true;
    case LIST_BUTTON_DELETE:
        return app->view->n_entries > 0;
    }
    return false;
}

static bool button_active(const App *app, ListButton action) {
    if (!app) {
        return false;
    }
    if (action == LIST_BUTTON_HIDDEN) {
        return app->view->show_hidden;
    }
    if (action == LIST_BUTTON_SEARCH) {
        return app->view->filtering;
    }
    return false;
}

ListButton listview_button_hit(const App *app, double mx, double my) {
    if (!app || my < TOOLBAR_Y || my >= TOOLBAR_Y + TOOLBAR_H) {
        return LIST_BUTTON_NONE;
    }

    for (size_t i = 0; i < sizeof BUTTONS / sizeof BUTTONS[0]; i++) {
        const ToolbarButton *b = &BUTTONS[i];
        if (mx >= b->x && mx < b->x + b->w && button_enabled(app, b->action)) {
            return b->action;
        }
    }
    return LIST_BUTTON_NONE;
}

bool listview_path_hit(const App *app, double mx, double my) {
    (void)app;
    return my >= PATH_Y && my < PATH_Y + PATH_H &&
           mx >= 8.0 && mx < g_layout.viewport_w - 8.0;
}

static void emit_button(Batch *b, const Font *font, const ToolbarButton *button,
                        const App *app) {
    bool enabled = button_enabled(app, button->action);
    bool active = button_active(app, button->action);
    uint32_t bg = enabled ? (active ? COL_BUTTON_ACTIVE : COL_BUTTON) : COL_BUTTON_DISABLED;
    uint32_t fg = enabled ? COL_TEXT : COL_DIM;
    r2d_draw_rect(b, button->x, TOOLBAR_Y, button->w, TOOLBAR_H, bg);

    bool overlay_up = app->menu.open || app->confirm.open;
    bool hover = !overlay_up && enabled &&
                 app->mouse_x >= button->x && app->mouse_x < button->x + button->w &&
                 app->mouse_y >= TOOLBAR_Y && app->mouse_y < TOOLBAR_Y + TOOLBAR_H;
    if (hover) {
        r2d_draw_rect(b, button->x, TOOLBAR_Y, button->w, TOOLBAR_H, COL_HOVER);
    }

    if (font) {
        float text_w = text_measure(font, button->label);
        float x = button->x + (button->w - text_w) * 0.5f;
        float baseline = TOOLBAR_Y + (TOOLBAR_H - font->px) * 0.5f + font->ascent;
        text_draw(b, font, x, baseline, button->label, fg);
    }
}

static float tab_width(const App *a) {
    float w = (g_layout.viewport_w - 56.0f) / (float)a->n_tabs;
    return w < 180.0f ? w : 180.0f;
}

static float tab_close_width(const App *a, float w) {
    if (a->n_tabs == 1) {
        return 0;
    }
    return clampf((w - TAB_GAP) * 0.5f, 0, TAB_CLOSE_W);
}

bool listview_tab_click(App *a, double mx, double my) {
    if (g_layout.top < TAB_Y + TAB_H || my < TAB_Y || my >= TAB_Y + TAB_H ||
        mx < 0 || a->n_tabs == 0) {
        return false;
    }
    float w = tab_width(a);
    if (w <= 0) { return false; }
    size_t index = (size_t)(mx / w);
    if (index < a->n_tabs) {
        float right = (float)(index + 1) * w - TAB_GAP;
        if (mx < right && mx >= right - tab_close_width(a, w)) {
            app_close_tab_at(a, index);
        } else if (mx < right) {
            app_select_tab(a, index);
        }
    } else if (mx < w * (float)a->n_tabs + 44) {
        app_new_tab(a);
    }
    return true;
}

static void breadcrumbs(Batch *batch, App *app, const Font *font, double click) {
    const char *path = app->view->cwd;
    float edit_x = g_layout.viewport_w - 72;
    float baseline = PATH_Y + (PATH_H - font->px) * 0.5f + font->ascent;
    if (!batch && (click >= edit_x || app->typing)) {
        app_begin_typed(app, NULL);
        return;
    }
    if (batch) { text_draw(batch, font, edit_x + 6, baseline, "Edit", COL_DIM); }
    float x = 14;
    const char *p = path;
    while (*p) {
        const char *end = p == path ? p + 1 : strchr(p, '/');
        if (!end) { end = p + strlen(p); }
        char label[PATH_MAX];
        size_t len = (size_t)(end - p);
        memcpy(label, p, len);
        label[len] = 0;
        float width = text_measure(font, label) + 14;
        if (!batch && click >= x && click < x + width && click < edit_x) {
            char target[PATH_MAX];
            size_t prefix = (size_t)(end - path);
            memcpy(target, path, prefix);
            target[prefix] = 0;
            if (*end) { app_open_path(app, target); } else { app_begin_typed(app, NULL); }
            return;
        }
        if (batch) {
            text_draw_limit(batch, font, x, baseline, label, COL_TEXT, edit_x);
            if (*end && p != path) { text_draw_limit(batch, font, x + width - 12, baseline, "/", COL_DIM, edit_x); }
        }
        x += width;
        if (x >= edit_x) { break; }
        p = *end == '/' ? end + 1 : end;
    }
    if (!batch) { app_begin_typed(app, NULL); }
}

void listview_breadcrumb_click(App *app, const Font *font, double mx) {
    if (font) { breadcrumbs(NULL, app, font, mx); }
    else { app_begin_typed(app, NULL); }
}

static void emit_chrome(Batch *b, App *app, const Font *font) {
    float header_h = g_layout.top;
    float status_h = g_layout.row_h;
    float status_y = g_layout.top + g_layout.viewport_h;
    r2d_draw_rect(b, 0.0f, 0.0f, g_layout.viewport_w, header_h, COL_HEADER);
    r2d_draw_rect(b, 0.0f, status_y, g_layout.viewport_w, status_h, COL_STATUS);

    if (!font) {
        return;
    }

    for (size_t i = 0; i < sizeof BUTTONS / sizeof BUTTONS[0]; i++) {
        emit_button(b, font, &BUTTONS[i], app);
    }

    if (app->n_tabs && g_layout.top >= TAB_Y + TAB_H) {
        float w = tab_width(app);
        float close_w = tab_close_width(app, w);
        for (size_t i = 0; i < app->n_tabs; i++) {
            float x = (float)i * w;
            float right = (float)(i + 1) * w - TAB_GAP;
            float close_x = right - close_w;
            r2d_draw_rect(b, x, TAB_Y, w - TAB_GAP, TAB_H, app->tabs[i] == app->view ? COL_BUTTON_ACTIVE : COL_BUTTON);
            text_draw_limit(b, font, x + 6, 135, path_basename(app->tabs[i]->cwd),
                            COL_TEXT, close_x - 4);
            if (close_w > 0) {
                bool hover = !app->menu.open && !app->confirm.open &&
                             app->mouse_x >= close_x && app->mouse_x < right &&
                             app->mouse_y >= TAB_Y && app->mouse_y < TAB_Y + TAB_H;
                if (hover) {
                    r2d_draw_rect(b, close_x, TAB_Y, close_w, TAB_H, COL_HOVER);
                }
                float glyph_w = text_measure(font, "x");
                text_draw_limit(b, font, close_x + clampf((close_w - glyph_w) * 0.5f, 0, close_w),
                                135, "x", hover ? COL_TEXT : COL_DIM, right);
            }
        }
        text_draw(b, font, (float)app->n_tabs * w + 12, 135, "+", COL_TEXT);
    }
    float header_base = PATH_Y + (PATH_H - font->px) * 0.5f + font->ascent;
    bool path_input = app->input_mode == INPUT_PATH;
    const char *path = path_input ? app->typed : app->view->cwd;
    if (path_input) {
        r2d_draw_rect(b, 8.0f, PATH_Y, g_layout.viewport_w - 16.0f,
                      PATH_H, COL_INPUT);
    } else {
        bool overlay_up = app->menu.open || app->confirm.open;
        if (!overlay_up && listview_path_hit(app, app->mouse_x, app->mouse_y)) {
            r2d_draw_rect(b, 8.0f, PATH_Y, g_layout.viewport_w - 16.0f,
                          PATH_H, COL_HOVER);
        }
    }
    if (!path_input) { breadcrumbs(b, app, font, -1); }
    if (path_input) {
        text_draw(b, font, 14.0f, header_base, path, COL_TEXT);
        char head[PATH_MAX];
        memcpy(head, path, app->typed_caret);
        head[app->typed_caret] = '\0';
        float cx = text_measure(font, head);
        r2d_draw_rect(b, 14.0f + cx + 1.0f, PATH_Y + 6.0f, 2.0f, PATH_H - 12.0f,
                      COL_TEXT);
    }

    float status_base = status_y + (status_h - font->px) * 0.5f + font->ascent;
    if (app->view->filtering) {
        char fbuf[320];
        snprintf(fbuf, sizeof fbuf, "Filter: %s", app->view->filter);
        text_draw(b, font, 12.0f, status_base, fbuf, COL_TEXT);
        float w = text_measure(font, fbuf);
        r2d_draw_rect(b, 12.0f + w + 2.0f, status_y + 6.0f, 2.0f, status_h - 12.0f, COL_TEXT);

        char cnt[32];
        snprintf(cnt, sizeof cnt, "(%zu)", app->view->n_entries);
        float cw = text_measure(font, cnt);
        text_draw(b, font, g_layout.viewport_w - cw - 12.0f, status_base, cnt, COL_DIM);
    } else {
        const char *status = app->status[0] ? app->status :
            "Buttons: Back Fwd Up Home Refresh Hidden   Keys: ^F filter  / path  1/2/3 sort";
        uint32_t col = app->status[0] ? COL_ERROR : COL_DIM;
        text_draw(b, font, 12.0f, status_base, status, col);

        size_t selected = 0;
        off_t sel_bytes = 0;
        for (size_t i = 0; i < app->view->n_entries; i++) {
            if (view_entry(app->view, i)->selected) {
                selected++;
                sel_bytes += view_entry(app->view, i)->size;
            }
        }

        char summary[64];
        if (selected > 0) {
            char size[32];
            fmt_size(size, sel_bytes);
            snprintf(summary, sizeof summary, "%zu of %zu selected - %s", selected,
                     app->view->n_entries, size);
        } else {
            snprintf(summary, sizeof summary, "%zu item%s", app->view->n_entries,
                     app->view->n_entries == 1 ? "" : "s");
        }
        float sw = text_measure(font, summary);
        text_draw(b, font, g_layout.viewport_w - sw - 12.0f, status_base, summary, COL_DIM);
    }
}

static bool is_cut_source(const App *app, const char *name) {
    if (app->clip.mode != CLIP_CUT || strcmp(app->clip.source_dir, app->view->cwd) != 0) {
        return false;
    }
    for (size_t i = 0; i < app->clip.n; i++) {
        if (strcmp(app->clip.names[i], name) == 0) {
            return true;
        }
    }
    return false;
}

void listview_emit_rows(Batch *b, App *app, const Font *font) {
    listview_emit(b, app);
    if (!b || !app || !font || g_layout.row_h <= 0.0f) {
        return;
    }

    size_t first = (size_t)((float)app->view->scroll_px / g_layout.row_h);
    size_t visible = (size_t)(g_layout.viewport_h / g_layout.row_h) + 2;
    size_t last = min_size(first + visible, app->view->n_entries);

    for (size_t i = first; i < last; i++) {
        Entry *e = view_entry(app->view, i);
        float y = g_layout.top + (float)i * g_layout.row_h - (float)app->view->scroll_px;
        float baseline = y + (g_layout.row_h - font->px) * 0.5f + font->ascent;
        uint32_t name_col = e->type == ENTRY_DIR ? COL_DIR_TEXT : COL_TEXT;
        if (is_cut_source(app, e->name)) {
            name_col = COL_DIM;
        }
        float right = g_layout.right ? g_layout.right : g_layout.viewport_w - g_layout.dock_w;
        if (app->other) {
            text_draw_limit(b, font, g_layout.x_name, baseline, e->name, name_col, right - 4);
            continue;
        }
        text_draw(b, font, g_layout.x_name, baseline, e->name, name_col);

        char date[32];
        fmt_date(date, e->mtime);
        text_draw(b, font, g_layout.x_date, baseline, date, COL_DIM);
        text_draw(b, font, g_layout.x_date + 230.0f, baseline, type_label(e->type), COL_DIM);

        if (e->type != ENTRY_DIR) {
            char size[32];
            fmt_size(size, e->size);
            text_draw(b, font, g_layout.x_size, baseline, size, COL_DIM);
        }
    }

}

void listview_emit_text(Batch *b, App *app, const Font *font) {
    listview_emit_rows(b, app, font);
    emit_chrome(b, app, font);  // drawn last so chrome covers any row overflow
}

ptrdiff_t listview_hit(const App *app, double mx, double my) {
    if (!app || g_layout.row_h <= 0.0f || mx < g_layout.x0 ||
        mx >= (g_layout.right ? g_layout.right : g_layout.viewport_w - g_layout.dock_w) || my < g_layout.top ||
        my >= g_layout.top + g_layout.viewport_h) {
        return -1;
    }

    size_t i = (size_t)((my - g_layout.top + (double)app->view->scroll_px) / g_layout.row_h);
    return i < app->view->n_entries ? (ptrdiff_t)i : -1;
}

void listview_scroll(App *app, double dy_px) {
    if (!app || g_layout.row_h <= 0.0f) {
        return;
    }

    float content = (float)app->view->n_entries * g_layout.row_h;
    float max_scroll = content > g_layout.viewport_h ? content - g_layout.viewport_h : 0.0f;
    float next = clampf((float)app->view->scroll_px - (float)dy_px, 0.0f, max_scroll);
    app->view->scroll_px = (size_t)next;
    app->dirty = true;
}

void listview_move_cursor(App *app, ptrdiff_t delta) {
    if (!app || app->view->n_entries == 0) {
        return;
    }

    ptrdiff_t cursor = app->view->cursor < 0 ? 0 : (ptrdiff_t)app->view->cursor;
    cursor += delta;
    if (cursor < 0) {
        cursor = 0;
    }
    if ((size_t)cursor >= app->view->n_entries) {
        cursor = (ptrdiff_t)app->view->n_entries - 1;
    }

    app->view->cursor = (int)cursor;
    if (app->preview.open) {
        char path[PATH_MAX];
        path_join(path, app->view->cwd, view_entry(app->view, cursor)->name);
        app_show_preview(app, path);
    }
    keep_cursor_visible(app);
    app->dirty = true;
}

void listview_page(App *app, ptrdiff_t pages) {
    if (!app || app->view->n_entries == 0 || g_layout.row_h <= 0.0f) {
        return;
    }

    ptrdiff_t rows = (ptrdiff_t)(g_layout.viewport_h / g_layout.row_h);
    if (rows < 1) {
        rows = 1;
    }
    listview_move_cursor(app, pages * rows);
}

void listview_click(App *app, double mx, double my, bool shift, bool ctrl) {
    ptrdiff_t hit = listview_hit(app, mx, my);
    if (!app || hit < 0) {
        return;
    }

    size_t i = (size_t)hit;
    if (ctrl) {
        view_entry(app->view, i)->selected = !view_entry(app->view, i)->selected;
    } else if (shift && app->view->cursor >= 0) {
        clear_selection(app);
        size_t a = min_size(i, (size_t)app->view->cursor);
        size_t b = max_size(i, (size_t)app->view->cursor);
        for (size_t k = a; k <= b; k++) {
            view_entry(app->view, k)->selected = true;
        }
    } else {
        clear_selection(app);
        view_entry(app->view, i)->selected = true;
    }

    app->view->cursor = (int)i;
    app_update_selection_properties(app);
    keep_cursor_visible(app);
    app->dirty = true;
}

void listview_activate(App *app, size_t i) {
    if (!app || i >= app->view->n_entries) {
        return;
    }

    Entry *e = view_entry(app->view, i);
    if (e->type == ENTRY_DIR) {
        app_enter_dir(app, e->name);
    } else {
        (void)app_open_file(app, e->name);
    }
}
