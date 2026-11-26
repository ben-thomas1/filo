#include "ui/overlay.h"

#include "fs/path.h"
#include "platform/platform.h"

#include <errno.h>
#include "ui/favourites.h"
#include "ui/listview.h"

#include <stdio.h>
#include <stdlib.h>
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
    MI_SEARCH, MI_RESTORE, MI_TERMINAL,
    MI_SPLIT, MI_COPY_OTHER, MI_MOVE_OTHER,
    MI_CUT,
    MI_COPY,
    MI_PASTE,
    MI_RENAME,
    MI_DELETE,
    MI_ADD_FAV,
    MI_PROPERTIES, MI_PREVIEW,
    MI_NEW_FOLDER,
    MI_NEW_FILE,
} MenuAction;

typedef struct {
    MenuAction action;
    const char *label;
} MenuRow;

#define MENU_MAX_ROWS 16

typedef struct {
    float x, y, w, h;
} Rect;

static bool in_rect(Rect r, double x, double y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static size_t menu_rows(const App *app, MenuRow rows[MENU_MAX_ROWS]) {
    size_t n = 0;
    if (app->menu.has_target) {
        char trash[PATH_MAX];
        app_trash_dir(trash);
        if (!strcmp(trash, app->view->cwd)) { rows[n++] = (MenuRow){ MI_RESTORE, "Restore" }; }
        rows[n++] = (MenuRow){ MI_CUT, "Cut" };
        rows[n++] = (MenuRow){ MI_COPY, "Copy" };
        rows[n++] = (MenuRow){ MI_RENAME, "Rename" };
        rows[n++] = (MenuRow){ MI_DELETE, "Delete" };
        if (app->menu.target >= 0 && (size_t)app->menu.target < app->view->n_entries &&
            view_entry(app->view, app->menu.target)->type == ENTRY_DIR) {
            rows[n++] = (MenuRow){ MI_ADD_FAV, "Add to Favourites" };
        }
        rows[n++] = (MenuRow){ MI_PREVIEW, "Preview" };
        rows[n++] = (MenuRow){ MI_PROPERTIES, "Properties" };
    }
    if (app->clip.mode != CLIP_NONE) {
        rows[n++] = (MenuRow){ MI_PASTE, "Paste" };
    }
    rows[n++] = (MenuRow){ MI_NEW_FOLDER, "New Folder" };
    rows[n++] = (MenuRow){ MI_NEW_FILE, "New File" };
    rows[n++] = (MenuRow){ MI_SEARCH, "Search subfolders" };
    rows[n++] = (MenuRow){ MI_TERMINAL, "Open terminal here" };
    rows[n++] = (MenuRow){ MI_SPLIT, app->other ? "Close split" : "Split view" };
    if (app->other && app->menu.has_target) {
        rows[n++] = (MenuRow){ MI_COPY_OTHER, "Copy to other pane" };
        rows[n++] = (MenuRow){ MI_MOVE_OTHER, "Move to other pane" };
    }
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

static Rect prop_rect(void) {
    ListLayout lay = listview_layout();
    return (Rect){ lay.viewport_w - lay.dock_w, lay.top, lay.dock_w, lay.viewport_h - lay.preview_h };
}

static Rect preview_rect(void) {
    ListLayout lay = listview_layout();
    return (Rect){ lay.viewport_w - lay.dock_w, lay.top + lay.viewport_h - lay.preview_h,
                   lay.dock_w, lay.preview_h };
}

bool overlay_dock_hit(double mx, double my) {
    return in_rect(prop_rect(), mx, my) || in_rect(preview_rect(), mx, my);
}

static Rect prop_close_rect(Rect panel) {
    return (Rect){ panel.x + panel.w - PROP_PAD - PROP_CLOSE_W,
                   panel.y + (PROP_TITLE_H - PROP_CLOSE_H) * 0.5f,
                   PROP_CLOSE_W, PROP_CLOSE_H };
}

static float prop_content_h(Rect panel) {
    return panel.h - PROP_TITLE_H - PROP_PAD;
}

static void dialog_buttons(Rect dlg, Rect *delete_btn, Rect *cancel_btn) {
    float by = dlg.y + dlg.h - DLG_PAD - DLG_BTN_H;
    *cancel_btn = (Rect){ dlg.x + dlg.w - DLG_PAD - DLG_BTN_W, by, DLG_BTN_W, DLG_BTN_H };
    *delete_btn = (Rect){ cancel_btn->x - DLG_PAD - DLG_BTN_W, by, DLG_BTN_W, DLG_BTN_H };
}

static void confirm_delete(App *app, ptrdiff_t target) {
    if (!app_capture_delete_targets(app, target)) {
        return;
    }
    ConfirmDialog *dialog = &app->confirm;
    if (dialog->n == 1) {
        snprintf(dialog->message, sizeof dialog->message, "Move '%s' to Trash?", dialog->names);
    } else {
        snprintf(dialog->message, sizeof dialog->message, "Move %zu items to Trash?", dialog->n);
    }
    dialog->open = true;
    app->dirty = true;
}

void overlay_confirm_delete(App *app) {
    if (app) {
        confirm_delete(app, app->view->cursor);
    }
}

bool overlay_active(const App *app) {
    return app && (app->menu.open || app->confirm.open);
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
    free(app->confirm.names);
    app->confirm = (ConfirmDialog){};
    if (hit >= 0) {
        app->view->cursor = (int)hit;
    }
    app->dirty = true;
}

void overlay_close(App *app) {
    if (!app) {
        return;
    }

    app->menu.open = false;
    free(app->confirm.names);
    app->confirm = (ConfirmDialog){};
    app->dirty = true;
}

void overlay_confirm(App *app) {
    if (!app || !app->confirm.open) {
        return;
    }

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
    case MI_SEARCH:
        overlay_close(app);
        app_begin_search(app);
        break;
    case MI_RESTORE:
        overlay_close(app);
        app_restore_trash(app, app->menu.target);
        break;
    case MI_TERMINAL: {
        char directory[PATH_MAX];
        const char *path = app->view->cwd;
        ptrdiff_t i = app->menu.target;
        if (i >= 0 && (size_t)i < app->view->n_entries && view_entry(app->view, i)->type == ENTRY_DIR) {
            path_join(directory, path, view_entry(app->view, i)->name);
            path = directory;
        }
        overlay_close(app);
        if (platform_open_terminal(path) != 0) { app_set_status(app, "Terminal: %s", strerror(errno)); }
        break;
    }
    case MI_SPLIT:
        overlay_close(app);
        app_toggle_split(app);
        break;
    case MI_COPY_OTHER:
    case MI_MOVE_OTHER:
        overlay_close(app);
        app_transfer_other(app, rows[idx].action == MI_COPY_OTHER ? CLIP_COPY : CLIP_CUT);
        break;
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
        confirm_delete(app, app->menu.target);
        break;
    case MI_NEW_FOLDER:
        overlay_close(app);
        app_begin_mkdir(app);
        break;
    case MI_ADD_FAV: {
        char p[PATH_MAX];
        path_join(p, app->view->cwd, view_entry(app->view, app->menu.target)->name);
        favourites_add(&favourites, p);
        overlay_close(app);
        break;
    }
    case MI_PREVIEW: {
        ptrdiff_t i = app->menu.target;
        app->menu.open = false;
        if (i >= 0 && (size_t)i < app->view->n_entries) {
            char path[PATH_MAX];
            path_join(path, app->view->cwd, view_entry(app->view, i)->name);
            app_show_preview(app, path);
        }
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

enum { PREVIEW_ROW_H = 22, PREVIEW_CELL_W = 12 };

static size_t visible_preview_rows(Rect panel) {
    float h = prop_content_h(panel);
    return h >= PREVIEW_ROW_H ? (size_t)(h / PREVIEW_ROW_H) : 1;
}

static uint64_t binary_last_row(const FilePreview *file, Rect panel) {
    uint64_t rows = (file->size + 15) / 16;
    size_t visible = visible_preview_rows(panel);
    return rows > visible ? rows - visible : 0;
}

bool overlay_consume_click(App *app, double mx, double my) {
    if (!app) {
        return false;
    }
    if (app->confirm.open) {
        return consume_dialog_click(app, mx, my);
    }
    if (app->menu.open) {
        return consume_menu_click(app, mx, my);
    }
    if (app->preview.open && in_rect(preview_rect(), mx, my)) {
        Rect panel = preview_rect();
        float top = panel.y + PROP_TITLE_H;
        float h = prop_content_h(panel);
        if (in_rect(prop_close_rect(panel), mx, my)) {
            app_close_preview(app);
        } else if (app->preview.file.binary && binary_last_row(&app->preview.file, panel) &&
                   mx >= panel.x + panel.w - PROP_SCROLLBAR_W - 2 && my >= top && my < top + h) {
            double fraction = (my - top) / (h > 1 ? h - 1 : 1);
            uint64_t last = binary_last_row(&app->preview.file, panel);
            app->preview.first_row = fraction >= 1 ? last : (uint64_t)(fraction * (double)last);
            app->preview.scroll_remainder = 0;
            app->dirty = true;
        }
        return true;
    }
    if (app->props.open && in_rect(prop_rect(), mx, my)) {
        if (in_rect(prop_close_rect(prop_rect()), mx, my)) {
            app_close_properties(app);
        }
        return true;
    }
    return false;
}

bool overlay_scroll(App *app, double mx, double my, double dx, double dy) {
    if (app && app->preview.open && in_rect(preview_rect(), mx, my)) {
        PreviewPane *pane = &app->preview;
        FilePreview *p = &pane->file;
        if (!p->stream) { return true; }
        Rect panel = preview_rect();
        size_t visible = visible_preview_rows(panel);
        pane->scroll_remainder -= dy / PREVIEW_ROW_H;
        int64_t delta = (int64_t)pane->scroll_remainder;
        pane->scroll_remainder -= (double)delta;
        if (delta < 0) {
            uint64_t back = (uint64_t)-delta;
            pane->first_row = back < pane->first_row ? pane->first_row - back : 0;
        } else if (p->binary) {
            uint64_t last = binary_last_row(p, panel);
            uint64_t next = pane->first_row + (uint64_t)delta;
            pane->first_row = next < last ? next : last;
        } else {
            char row[PREVIEW_LINE];
            while (delta-- > 0 && preview_row(p, pane->first_row + visible, row)) {
                pane->first_row++;
            }
        }
        size_t columns = p->binary ? (p->size > UINT32_MAX ? 75 : 67) : PREVIEW_LINE - 1;
        float max_x = (float)columns * PREVIEW_CELL_W + 2 * PROP_PAD - panel.w;
        pane->scroll_x -= (float)dx;
        if (pane->scroll_x > max_x) { pane->scroll_x = max_x; }
        if (pane->scroll_x < 0) { pane->scroll_x = 0; }
        app->dirty = true;
        return true;
    }
    if (!app || !app->props.open || !in_rect(prop_rect(), mx, my)) {
        return false;
    }

    float max_scroll = app->props.max_scroll;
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

static size_t prop_row_length(const Font *font, const char *line, float width) {
    size_t i = 0, last_space = 0;
    float used = 0.0f;
    for (; line[i]; i++) {
        unsigned char ch = (unsigned char)line[i];
        if (ch >= ' ' && ch <= '~') {
            used += font->glyphs[ch - ' '].advance;
        }
        if (used > width && i > 0) {
            return last_space ? last_space : i;
        }
        if (ch == ' ') {
            last_space = i + 1;
        }
    }
    return i;
}

static void emit_props(Batch *b, App *app, const Font *font) {
    Rect panel = prop_rect();
    if (panel.h <= 0 || panel.w <= 0) {
        return;
    }
    emit_panel(b, panel, COL_PANEL_BG, COL_PANEL_BORDER);

    Rect title = { panel.x, panel.y, panel.w, PROP_TITLE_H };
    emit_label(b, font, title, "Properties", COL_TEXT, PROP_PAD);

    Rect close = prop_close_rect(panel);
    emit_button(b, font, close, "Close", COL_BTN, in_rect(close, app->mouse_x, app->mouse_y));

    float content_top = panel.y + PROP_TITLE_H;
    float content_h = prop_content_h(panel);
    if (app->props.selection_count > 1) {
        char count[96];
        snprintf(count, sizeof count, "%zu selected | %llu B%s", app->props.selection_count,
                 app->props.selection_bytes, app->props.selection_scan ? " (scanning)" : "");
        text_draw_limit(b, font, panel.x + PROP_PAD, content_top + font->ascent,
                        count, COL_TEXT, panel.x + panel.w - 4);
        content_top += PROP_LINE_H;
        content_h -= PROP_LINE_H;
    }
    float content_bottom = content_top + content_h;
    float x = panel.x + PROP_PAD;

    if (content_h <= 0) {
        return;
    }
    float width = panel.w - 2 * PROP_PAD - PROP_SCROLLBAR_W;
    size_t rows = 0;
    for (size_t i = 0; i < app->props.n_lines; i++) {
        for (const char *p = app->props.lines[i]; *p; p += prop_row_length(font, p, width)) {
            rows++;
        }
    }
    float content = (float)rows * PROP_LINE_H;
    float max_scroll = content > content_h ? content - content_h : 0.0f;
    app->props.max_scroll = max_scroll;
    if (app->props.scroll > max_scroll) {
        app->props.scroll = max_scroll;
    }
    float ly = content_top - app->props.scroll;
    for (size_t i = 0; i < app->props.n_lines && ly < content_bottom; i++) {
        const char *p = app->props.lines[i];
        while (*p && ly < content_bottom) {
            size_t len = prop_row_length(font, p, width);
            if (ly >= content_top && ly + PROP_LINE_H <= content_bottom) {
                char row[INFO_LINE_MAX];
                memcpy(row, p, len);
                row[len] = '\0';
                float baseline = ly + (PROP_LINE_H - font->px) * 0.5f + font->ascent;
                text_draw(b, font, x, baseline, row, COL_TEXT);
            }
            ly += PROP_LINE_H;
            p += len;
        }
    }
    if (max_scroll > 0.0f) {
        float track_x = panel.x + panel.w - PROP_SCROLLBAR_W - 2.0f;
        r2d_draw_rect(b, track_x, content_top, PROP_SCROLLBAR_W, content_h, COL_SCROLL_TRACK);
        float thumb_h = content_h * (content_h / content);
        if (thumb_h < 16.0f) {
            thumb_h = 16.0f;
        }
        float thumb_y = content_top + (app->props.scroll / max_scroll) * (content_h - thumb_h);
        r2d_draw_rect(b, track_x, thumb_y, PROP_SCROLLBAR_W, thumb_h, COL_SCROLL_THUMB);
    }
}

static void emit_preview(Batch *b, App *app, const Font *font) {
    Rect panel = preview_rect();
    if (panel.w <= 0 || panel.h <= 0) { return; }
    emit_panel(b, panel, COL_PANEL_BG, COL_PANEL_BORDER);
    Rect close = prop_close_rect(panel);
    char title[PATH_MAX + 16];
    snprintf(title, sizeof title, "Preview: %s", path_basename(app->preview.path));
    text_draw_limit(b, font, panel.x + PROP_PAD, panel.y + 32, title, COL_TEXT, close.x - 4);
    emit_button(b, font, close, "Close", COL_BTN, in_rect(close, app->mouse_x, app->mouse_y));
    float x = panel.x + PROP_PAD;
    float y = panel.y + PROP_TITLE_H;
    float h = prop_content_h(panel);
    float w = panel.w - 2 * PROP_PAD;
    if (h < PREVIEW_ROW_H || w <= 0) { return; }
    FilePreview *p = &app->preview.file;
    if (p->rgba) {
        float scale = w / p->width;
        if (scale * p->height > h) { scale = h / p->height; }
        r2d_draw_glyph(b, x, y, scale*p->width, scale*p->height,
                       0.5f/ATLAS_W, (ATLAS_H-THUMB_SIZE+0.5f)/ATLAS_H,
                       (p->width-0.5f)/ATLAS_W, (ATLAS_H-THUMB_SIZE+p->height-0.5f)/ATLAS_H, 0xffffffff);
        return;
    }
    if (!p->stream || !p->size) {
        const char *message = app->preview.pending ? "Loading..." : p->stream ? "Empty file" : "No file preview";
        text_draw_limit(b, font, x, y + font->ascent, message, COL_DIM, x + w);
        return;
    }
    size_t rows = visible_preview_rows(panel);
    if (p->binary) {
        uint64_t last = binary_last_row(p, panel);
        if (app->preview.first_row > last) { app->preview.first_row = last; }
        if (last) {
            float track = panel.x + panel.w - PROP_SCROLLBAR_W - 2;
            float thumb = h * (float)((double)rows / ((double)rows + (double)last));
            if (thumb < 12) { thumb = 12; }
            float pos = (h - thumb) * (float)((double)app->preview.first_row / (double)last);
            r2d_draw_rect(b, track, y, PROP_SCROLLBAR_W, h, COL_SCROLL_TRACK);
            r2d_draw_rect(b, track, y + pos, PROP_SCROLLBAR_W, thumb, COL_SCROLL_THUMB);
        }
    }
    char line[PREVIEW_LINE];
    for (size_t i = 0; i < rows && preview_row(p, app->preview.first_row + i, line); i++) {
        float cell = x - app->preview.scroll_x;
        for (const unsigned char *c = (const unsigned char *)line; *c && cell + PREVIEW_CELL_W <= x + w;
             c++, cell += PREVIEW_CELL_W) {
            if (cell < x || *c < 32 || *c > 126) { continue; }
            const Glyph *g = &font->glyphs[*c - 32];
            if (g->w <= 0 || g->h <= 0) { continue; }
            float scale = 0.70f;
            if (g->w * scale > PREVIEW_CELL_W) { scale = PREVIEW_CELL_W / g->w; }
            r2d_draw_glyph(b, cell + (PREVIEW_CELL_W - g->w*scale)*0.5f, y + 17 + g->yoff*scale,
                           g->w*scale, g->h*scale, g->u0, g->v0, g->u1, g->v1, COL_TEXT);
        }
        y += PREVIEW_ROW_H;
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

    if (app->input_mode == INPUT_SEARCH) {
        ListLayout lay = listview_layout();
        float bottom = lay.top + lay.viewport_h;
        r2d_draw_rect(b,0,0,lay.viewport_w,bottom,COL_PANEL_BG);
        text_draw_limit(b,font,12,30,"Search subfolders | Enter to search | Click a result to reveal | Esc to close",COL_DIM,lay.viewport_w-10);
        text_draw_limit(b,font,12,64,app->typed,COL_TEXT,lay.viewport_w-10);
        size_t count = search_count(app->search);
        char status[PATH_MAX];
        int err = search_error(app->search);
        snprintf(status,sizeof status,"%zu matches%s%s%s",count,search_running(app->search) ? " (searching)" : "",
                 err ? " | Partial results: " : "",err ? strerror(err) : "");
        text_draw_limit(b,font,12,96,app->search || !app->status[0] ? status : app->status,COL_DIM,lay.viewport_w-10);
        char path[PATH_MAX];
        for (size_t i=app->search_first; i<count; i++) {
            float y = 108+(float)(i-app->search_first)*32;
            if (y+32 > bottom || !search_path(app->search,i,path)) { break; }
            size_t prefix = strlen(app->view->cwd);
            const char *relative = path+prefix;
            if (*relative=='/') { relative++; }
            text_draw_limit(b,font,12,y+font->ascent,relative,COL_TEXT,lay.viewport_w-10);
        }
        return;
    }
    if (app->input_mode == INPUT_BATCH) {
        ListLayout lay = listview_layout();
        float y = 10;
        r2d_draw_rect(b, 0, 0, lay.viewport_w, lay.top + lay.viewport_h, COL_PANEL_BG);
        text_draw(b, font, 12, y+font->ascent, "Batch rename: find/replacement or prefix-###", COL_TEXT);
        y += 36;
        text_draw_limit(b, font, 12, y+font->ascent, app->typed, COL_TEXT, lay.viewport_w-10);
        y += 36;
        text_draw_limit(b, font, 12, y+font->ascent, app->batch_valid ? "Enter applies | Esc cancels | Scroll to review" : app->status, COL_DIM, lay.viewport_w-10);
        y += 36;
        for (size_t i = app->batch_first; i < app->batch.n && y+32 <= lay.top+lay.viewport_h; i++, y+=32) {
            UndoMove *m = &app->batch.moves[i];
            text_draw_limit(b,font,12,y+font->ascent,path_basename(m->from),COL_TEXT,lay.viewport_w/2-10);
            text_draw_limit(b,font,lay.viewport_w/2,y+font->ascent,path_basename(m->to),COL_DIM,lay.viewport_w-10);
        }
        return;
    }
    if (app->preview.open) { emit_preview(b, app, font); }
    if (app->props.open) {
        emit_props(b, app, font);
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
    if (app->drag.active) {
        emit_drag_ghost(b, app, font);
    }
}
