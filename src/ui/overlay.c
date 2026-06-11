#include "ui/overlay.h"

#include "fs/path.h"
#include "ui/favourites.h"
#include "ui/listview.h"

#include <stdio.h>
#include <string.h>

enum {
    MENU_W = 220,
    MENU_ROW_H = 36,
    DLG_W = 480,
    DLG_H = 150,
    DLG_BTN_W = 130,
    DLG_BTN_H = 42,
    DLG_PAD = 20,
    NAME_W = 520,
    NAME_H = 96,
    PROP_MARGIN = 40,
    PROP_MAX_W = 760,
    PROP_MAX_H = 600,
    PROP_TITLE_H = 48,
    PROP_LINE_H = 26,
    PROP_CLOSE_W = 90,
    PROP_CLOSE_H = 32,
    PROP_PAD = 16,
    PROP_SCROLLBAR_W = 8,
};

enum {
    COL_SHADE = 0x99000000u,
    COL_MENU_BG = 0xff2e2e2eu,
    COL_MENU_BORDER = 0xff121212u,
    COL_HOVER = 0x22ffffffu,
    COL_PANEL_BG = 0xff262626u,
    COL_PANEL_BORDER = 0xff121212u,
    COL_BTN = 0xff3a3a3au,
    COL_BTN_DANGER = 0xff7a2f2fu,
    COL_INPUT = 0xff333333u,
    COL_CARET = 0xffe7e0d0u,
    COL_TEXT = 0xffe7e0d0u,
    COL_DIM = 0xff9a9a9au,
    COL_SCROLL_TRACK = 0xff1c1c1cu,
    COL_SCROLL_THUMB = 0xff5a5a5au,
};

typedef enum {
    MI_CUT,
    MI_COPY,
    MI_PASTE,
    MI_RENAME,
    MI_DELETE,
    MI_ADD_FAV,
    MI_PROPERTIES,
    MI_NEW_FOLDER,
    MI_NEW_FILE,
} MenuAction;

typedef struct {
    MenuAction action;
    const char *label;
} MenuRow;

#define MENU_MAX_ROWS 9

typedef struct {
    float x, y, w, h;
} Rect;

static bool in_rect(Rect r, double x, double y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static size_t menu_rows(const App *app, MenuRow rows[MENU_MAX_ROWS]) {
    size_t n = 0;
    if (app->menu.has_target) {
        rows[n++] = (MenuRow){ MI_CUT, "Cut" };
        rows[n++] = (MenuRow){ MI_COPY, "Copy" };
        rows[n++] = (MenuRow){ MI_RENAME, "Rename" };
        rows[n++] = (MenuRow){ MI_DELETE, "Delete" };
        if (app->menu.target >= 0 && (size_t)app->menu.target < app->n_entries &&
            app->entries[app->menu.target].type == ENTRY_DIR) {
            rows[n++] = (MenuRow){ MI_ADD_FAV, "Add to Favourites" };
        }
        rows[n++] = (MenuRow){ MI_PROPERTIES, "Properties" };
    }
    if (app->clip.mode != CLIP_NONE) {
        rows[n++] = (MenuRow){ MI_PASTE, "Paste" };
    }
    rows[n++] = (MenuRow){ MI_NEW_FOLDER, "New Folder" };
    rows[n++] = (MenuRow){ MI_NEW_FILE, "New File" };
    return n;
}

static Rect menu_rect(const App *app, size_t n_rows) {
    ListLayout lay = listview_layout();
    float h = (float)n_rows * MENU_ROW_H;
    float x = app->menu.x;
    float y = app->menu.y;
    if (x + MENU_W > lay.viewport_w) {
        x = lay.viewport_w - MENU_W;
    }
    if (y + h > lay.viewport_h) {
        y = lay.viewport_h - h;
    }
    if (x < 0.0f) {
        x = 0.0f;
    }
    if (y < 0.0f) {
        y = 0.0f;
    }
    return (Rect){ x, y, MENU_W, h };
}

static Rect dialog_rect(void) {
    ListLayout lay = listview_layout();
    return (Rect){ (lay.viewport_w - DLG_W) * 0.5f, (lay.viewport_h - DLG_H) * 0.5f,
                   DLG_W, DLG_H };
}

static Rect name_rect(void) {
    ListLayout lay = listview_layout();
    return (Rect){ (lay.viewport_w - NAME_W) * 0.5f, (lay.viewport_h - NAME_H) * 0.5f,
                   NAME_W, NAME_H };
}

static float fminf_(float a, float b) {
    return a < b ? a : b;
}

static Rect prop_rect(void) {
    ListLayout lay = listview_layout();
    float w = fminf_(PROP_MAX_W, lay.viewport_w - 2.0f * PROP_MARGIN);
    float h = fminf_(PROP_MAX_H, lay.viewport_h - 2.0f * PROP_MARGIN);
    return (Rect){ (lay.viewport_w - w) * 0.5f, (lay.viewport_h - h) * 0.5f, w, h };
}

static Rect prop_close_rect(Rect panel) {
    return (Rect){ panel.x + panel.w - PROP_PAD - PROP_CLOSE_W,
                   panel.y + (PROP_TITLE_H - PROP_CLOSE_H) * 0.5f,
                   PROP_CLOSE_W, PROP_CLOSE_H };
}

static float prop_content_h(Rect panel) {
    return panel.h - PROP_TITLE_H - PROP_PAD;
}

static float prop_max_scroll(const App *app, Rect panel) {
    float content = (float)app->props.n_lines * PROP_LINE_H;
    float view = prop_content_h(panel);
    return content > view ? content - view : 0.0f;
}

static void dialog_buttons(Rect dlg, Rect *delete_btn, Rect *cancel_btn) {
    float by = dlg.y + dlg.h - DLG_PAD - DLG_BTN_H;
    *cancel_btn = (Rect){ dlg.x + dlg.w - DLG_PAD - DLG_BTN_W, by, DLG_BTN_W, DLG_BTN_H };
    *delete_btn = (Rect){ cancel_btn->x - DLG_PAD - DLG_BTN_W, by, DLG_BTN_W, DLG_BTN_H };
}

static void build_confirm_message(const App *app, char out[PATH_MAX]) {
    size_t sel = 0;
    bool has_dir = false;
    for (size_t i = 0; i < app->n_entries; i++) {
        if (app->entries[i].selected) {
            sel++;
            has_dir |= app->entries[i].type == ENTRY_DIR;
        }
    }

    (void)has_dir;
    if (sel > 0) {
        snprintf(out, PATH_MAX, "Move %zu item%s to Trash?", sel, sel == 1 ? "" : "s");
    } else if (app->menu.target >= 0 && (size_t)app->menu.target < app->n_entries) {
        const Entry *e = &app->entries[app->menu.target];
        snprintf(out, PATH_MAX, "Move '%s' to Trash?", e->name);
    } else {
        snprintf(out, PATH_MAX, "Move to Trash?");
    }
}

void overlay_confirm_delete(App *app) {
    if (!app || app->n_entries == 0) {
        return;
    }
    size_t sel = 0;
    for (size_t i = 0; i < app->n_entries; i++) {
        sel += app->entries[i].selected ? 1u : 0u;
    }
    if (sel == 0) {
        if (app->cursor < 0) {
            return;
        }
        app->menu.target = app->cursor;
    }
    build_confirm_message(app, app->confirm.message);
    app->confirm.open = true;
    app->dirty = true;
}

bool overlay_active(const App *app) {
    return app && (app->menu.open || app->confirm.open || app->props.open);
}

void overlay_open_menu(App *app, double mx, double my) {
    if (!app) {
        return;
    }

    ptrdiff_t hit = listview_hit(app, mx, my);
    app->menu.open = true;
    app->menu.x = (float)mx;
    app->menu.y = (float)my;
    app->menu.target = hit;
    app->menu.has_target = hit >= 0;
    app->confirm.open = false;
    if (hit >= 0) {
        app->cursor = (int)hit;
    }
    app->dirty = true;
}

void overlay_close(App *app) {
    if (!app) {
        return;
    }

    app->menu.open = false;
    app->confirm.open = false;
    if (app->props.open) {
        app_close_properties(app);
    }
    app->dirty = true;
}

void overlay_confirm(App *app) {
    if (!app || !app->confirm.open) {
        return;
    }

    app->confirm.open = false;
    app_delete_targets(app);
}

static bool consume_dialog_click(App *app, double mx, double my) {
    Rect dlg = dialog_rect();
    Rect del;
    Rect cancel;
    dialog_buttons(dlg, &del, &cancel);

    if (in_rect(del, mx, my)) {
        overlay_confirm(app);
    } else if (in_rect(cancel, mx, my)) {
        overlay_close(app);
    }
    return true;
}

static bool consume_menu_click(App *app, double mx, double my) {
    MenuRow rows[MENU_MAX_ROWS];
    size_t n = menu_rows(app, rows);
    Rect box = menu_rect(app, n);

    if (!in_rect(box, mx, my)) {
        overlay_close(app);
        return true;
    }

    size_t idx = (size_t)((my - box.y) / MENU_ROW_H);
    if (idx >= n) {
        overlay_close(app);
        return true;
    }

    switch (rows[idx].action) {
    case MI_CUT:
        overlay_close(app);
        app_clipboard_set(app, CLIP_CUT);
        break;
    case MI_COPY:
        overlay_close(app);
        app_clipboard_set(app, CLIP_COPY);
        break;
    case MI_PASTE:
        overlay_close(app);
        app_paste(app);
        break;
    case MI_RENAME:
        overlay_close(app);
        app_begin_rename(app);
        break;
    case MI_DELETE:
        app->menu.open = false;
        build_confirm_message(app, app->confirm.message);
        app->confirm.open = true;
        app->dirty = true;
        break;
    case MI_NEW_FOLDER:
        overlay_close(app);
        app_begin_mkdir(app);
        break;
    case MI_ADD_FAV: {
        char p[PATH_MAX];
        path_join(p, app->cwd, app->entries[app->menu.target].name);
        favourites_add(&favourites, p);
        overlay_close(app);
        break;
    }
    case MI_PROPERTIES:
        app->menu.open = false;
        app_show_properties(app);
        break;
    case MI_NEW_FILE:
        overlay_close(app);
        app_begin_newfile(app);
        break;
    }
    return true;
}

static bool consume_props_click(App *app, double mx, double my) {
    Rect panel = prop_rect();
    Rect close = prop_close_rect(panel);
    if (in_rect(close, mx, my) || !in_rect(panel, mx, my)) {
        app_close_properties(app);
    }
    return true;
}

bool overlay_consume_click(App *app, double mx, double my) {
    if (!app) {
        return false;
    }
    if (app->props.open) {
        return consume_props_click(app, mx, my);
    }
    if (app->confirm.open) {
        return consume_dialog_click(app, mx, my);
    }
    if (app->menu.open) {
        return consume_menu_click(app, mx, my);
    }
    return false;
}

bool overlay_scroll(App *app, double dy) {
    if (!app || !app->props.open) {
        return false;
    }

    Rect panel = prop_rect();
    float max_scroll = prop_max_scroll(app, panel);
    float next = app->props.scroll - (float)dy;
    if (next < 0.0f) {
        next = 0.0f;
    }
    if (next > max_scroll) {
        next = max_scroll;
    }
    app->props.scroll = next;
    app->dirty = true;
    return true;
}

static void emit_panel(Batch *b, Rect r, uint32_t bg, uint32_t border) {
    r2d_draw_rect(b, r.x - 2.0f, r.y - 2.0f, r.w + 4.0f, r.h + 4.0f, border);
    r2d_draw_rect(b, r.x, r.y, r.w, r.h, bg);
}

static void emit_label(Batch *b, const Font *font, Rect r, const char *s,
                       uint32_t col, float pad) {
    float baseline = r.y + (r.h - font->px) * 0.5f + font->ascent;
    text_draw(b, font, r.x + pad, baseline, s, col);
}

static void emit_button(Batch *b, const Font *font, Rect r, const char *label,
                        uint32_t bg, bool hover) {
    r2d_draw_rect(b, r.x, r.y, r.w, r.h, bg);
    if (hover) {
        r2d_draw_rect(b, r.x, r.y, r.w, r.h, COL_HOVER);
    }
    float tw = text_measure(font, label);
    float baseline = r.y + (r.h - font->px) * 0.5f + font->ascent;
    text_draw(b, font, r.x + (r.w - tw) * 0.5f, baseline, label, COL_TEXT);
}

static void emit_menu(Batch *b, App *app, const Font *font) {
    MenuRow rows[MENU_MAX_ROWS];
    size_t n = menu_rows(app, rows);
    Rect box = menu_rect(app, n);
    emit_panel(b, box, COL_MENU_BG, COL_MENU_BORDER);

    for (size_t i = 0; i < n; i++) {
        Rect row = { box.x, box.y + (float)i * MENU_ROW_H, box.w, MENU_ROW_H };
        if (in_rect(row, app->mouse_x, app->mouse_y)) {
            r2d_draw_rect(b, row.x, row.y, row.w, row.h, COL_HOVER);
        }
        emit_label(b, font, row, rows[i].label, COL_TEXT, 14.0f);
    }
}

static void emit_confirm(Batch *b, App *app, const Font *font) {
    ListLayout lay = listview_layout();
    r2d_draw_rect(b, 0.0f, 0.0f, lay.viewport_w, lay.viewport_h, COL_SHADE);

    Rect dlg = dialog_rect();
    emit_panel(b, dlg, COL_PANEL_BG, COL_PANEL_BORDER);

    Rect msg = { dlg.x, dlg.y + DLG_PAD, dlg.w, (float)font->px + 8.0f };
    emit_label(b, font, msg, app->confirm.message, COL_TEXT, DLG_PAD);

    Rect del;
    Rect cancel;
    dialog_buttons(dlg, &del, &cancel);
    bool del_hot = in_rect(del, app->mouse_x, app->mouse_y);
    bool cancel_hot = in_rect(cancel, app->mouse_x, app->mouse_y);
    emit_button(b, font, del, "Delete", COL_BTN_DANGER, del_hot);
    emit_button(b, font, cancel, "Cancel", COL_BTN, cancel_hot);
}

static void emit_name_box(Batch *b, App *app, const Font *font) {
    ListLayout lay = listview_layout();
    r2d_draw_rect(b, 0.0f, 0.0f, lay.viewport_w, lay.viewport_h, COL_SHADE);

    Rect box = name_rect();
    emit_panel(b, box, COL_PANEL_BG, COL_PANEL_BORDER);

    const char *title = app->input_mode == INPUT_RENAME ? "Rename to:"
                        : app->input_mode == INPUT_NEWFILE ? "New file name:"
                        : "New folder name:";
    Rect title_r = { box.x, box.y + 12.0f, box.w, (float)font->px + 4.0f };
    emit_label(b, font, title_r, title, COL_DIM, DLG_PAD);

    Rect field = { box.x + DLG_PAD, box.y + box.h - DLG_PAD - DLG_BTN_H,
                   box.w - 2.0f * DLG_PAD, DLG_BTN_H };
    r2d_draw_rect(b, field.x, field.y, field.w, field.h, COL_INPUT);
    float baseline = field.y + (field.h - font->px) * 0.5f + font->ascent;
    text_draw(b, font, field.x + 8.0f, baseline, app->typed, COL_TEXT);
    char head[PATH_MAX];
    memcpy(head, app->typed, app->typed_caret);
    head[app->typed_caret] = '\0';
    float cx = text_measure(font, head);
    r2d_draw_rect(b, field.x + 8.0f + cx + 1.0f, field.y + 6.0f, 2.0f,
                  field.h - 12.0f, COL_CARET);
}

static void emit_props(Batch *b, App *app, const Font *font) {
    ListLayout lay = listview_layout();
    r2d_draw_rect(b, 0.0f, 0.0f, lay.viewport_w, lay.viewport_h, COL_SHADE);

    Rect panel = prop_rect();
    emit_panel(b, panel, COL_PANEL_BG, COL_PANEL_BORDER);

    Rect title = { panel.x, panel.y, panel.w, PROP_TITLE_H };
    emit_label(b, font, title, "Properties", COL_TEXT, PROP_PAD);

    Rect close = prop_close_rect(panel);
    emit_button(b, font, close, "Close", COL_BTN, in_rect(close, app->mouse_x, app->mouse_y));

    float content_top = panel.y + PROP_TITLE_H;
    float content_h = prop_content_h(panel);
    float content_bottom = content_top + content_h;
    float x = panel.x + PROP_PAD;

    for (size_t i = 0; i < app->props.n_lines; i++) {
        float ly = content_top + (float)i * PROP_LINE_H - app->props.scroll;
        if (ly < content_top || ly + PROP_LINE_H > content_bottom) {
            continue;
        }
        float baseline = ly + (PROP_LINE_H - font->px) * 0.5f + font->ascent;
        text_draw(b, font, x, baseline, app->props.lines[i], COL_TEXT);
    }

    float max_scroll = prop_max_scroll(app, panel);
    if (max_scroll > 0.0f) {
        float track_x = panel.x + panel.w - PROP_SCROLLBAR_W - 2.0f;
        r2d_draw_rect(b, track_x, content_top, PROP_SCROLLBAR_W, content_h, COL_SCROLL_TRACK);
        float content = (float)app->props.n_lines * PROP_LINE_H;
        float thumb_h = content_h * (content_h / content);
        if (thumb_h < 16.0f) {
            thumb_h = 16.0f;
        }
        float thumb_y = content_top + (app->props.scroll / max_scroll) * (content_h - thumb_h);
        r2d_draw_rect(b, track_x, thumb_y, PROP_SCROLLBAR_W, thumb_h, COL_SCROLL_THUMB);
    }
}

static void emit_drag_ghost(Batch *b, App *app, const Font *font) {
    char label[256];
    if (app->drag.n == 1) {
        snprintf(label, sizeof label, "%s", app->drag.names[0]);
    } else {
        snprintf(label, sizeof label, "%zu items", app->drag.n);
    }

    float pad = 8.0f;
    Rect box = { (float)app->mouse_x + 14.0f, (float)app->mouse_y + 14.0f,
                 text_measure(font, label) + 2.0f * pad, (float)font->px + 2.0f * pad };
    emit_panel(b, box, COL_PANEL_BG, COL_PANEL_BORDER);
    float baseline = box.y + (box.h - font->px) * 0.5f + font->ascent;
    text_draw(b, font, box.x + pad, baseline, label, COL_TEXT);
}

void overlay_emit(Batch *b, App *app, const Font *font) {
    if (!b || !app || !font) {
        return;
    }

    if (app->input_mode == INPUT_RENAME || app->input_mode == INPUT_MKDIR ||
        app->input_mode == INPUT_NEWFILE) {
        emit_name_box(b, app, font);
    }
    if (app->menu.open) {
        emit_menu(b, app, font);
    }
    if (app->confirm.open) {
        emit_confirm(b, app, font);
    }
    if (app->props.open) {
        emit_props(b, app, font);
    }
    if (app->drag.active) {
        emit_drag_ghost(b, app, font);
    }
}
