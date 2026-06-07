#include "ui/listview.h"

#include <stdint.h>

enum {
    COL_SELECT = 0x663f8cffu,
    COL_CURSOR = 0x40333333u,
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
    for (size_t i = 0; i < app->n_entries; i++) {
        app->entries[i].selected = false;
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

    size_t first = (size_t)((float)app->scroll_px / g_layout.row_h);
    size_t visible = (size_t)(g_layout.viewport_h / g_layout.row_h) + 2;
    size_t last = min_size(first + visible, app->n_entries);

    for (size_t i = first; i < last; i++) {
        float y = g_layout.top + (float)i * g_layout.row_h - (float)app->scroll_px;
        if (app->entries[i].selected) {
            r2d_draw_rect(b, 0.0f, y, g_layout.viewport_w, g_layout.row_h, COL_SELECT);
        } else if (app->cursor >= 0 && (size_t)app->cursor == i) {
            r2d_draw_rect(b, 0.0f, y, g_layout.viewport_w, g_layout.row_h, COL_CURSOR);
        }
    }
}

ptrdiff_t listview_hit(const App *app, double mx, double my) {
    (void)mx;
    if (!app || g_layout.row_h <= 0.0f || my < g_layout.top) {
        return -1;
    }

    size_t i = (size_t)((my - g_layout.top + (double)app->scroll_px) / g_layout.row_h);
    return i < app->n_entries ? (ptrdiff_t)i : -1;
}

void listview_scroll(App *app, double dy_px) {
    if (!app || g_layout.row_h <= 0.0f) {
        return;
    }

    float content = (float)app->n_entries * g_layout.row_h;
    float max_scroll = content > g_layout.viewport_h ? content - g_layout.viewport_h : 0.0f;
    float next = clampf((float)app->scroll_px - (float)dy_px, 0.0f, max_scroll);
    app->scroll_px = (size_t)next;
    app->dirty = true;
}

void listview_click(App *app, double mx, double my, bool shift, bool ctrl) {
    ptrdiff_t hit = listview_hit(app, mx, my);
    if (!app || hit < 0) {
        return;
    }

    size_t i = (size_t)hit;
    if (ctrl) {
        app->entries[i].selected = !app->entries[i].selected;
    } else if (shift && app->cursor >= 0) {
        clear_selection(app);
        size_t a = min_size(i, (size_t)app->cursor);
        size_t b = max_size(i, (size_t)app->cursor);
        for (size_t k = a; k <= b; k++) {
            app->entries[k].selected = true;
        }
    } else {
        clear_selection(app);
        app->entries[i].selected = true;
    }

    app->cursor = (int)i;
    app->dirty = true;
}

void listview_activate(App *app, size_t i) {
    if (!app || i >= app->n_entries) {
        return;
    }

    Entry *e = &app->entries[i];
    if (e->type == ENTRY_DIR) {
        app_enter_dir(app, e->name);
    } else {
        (void)app_open_file(app, e->name);
    }
}
