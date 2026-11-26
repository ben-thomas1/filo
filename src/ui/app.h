#ifndef FILO_UI_APP_H
#define FILO_UI_APP_H

#include "config.h"
#include "fs/dir.h"
#include "fs/info.h"
#include "fs/preview.h"
#include "fs/search.h"
#include "memory.h"

#include <limits.h>
#include <stddef.h>

typedef enum {
    INPUT_NONE,
    INPUT_PATH,
    INPUT_RENAME,
    INPUT_BATCH,
    INPUT_SEARCH,
    INPUT_MKDIR,
    INPUT_NEWFILE,
} InputMode;

typedef struct {
    bool open;
    float x, y;
    ptrdiff_t target;
    bool has_target;
} ContextMenu;

typedef struct {
    bool open;
    char message[PATH_MAX];
    char source_dir[PATH_MAX];
    char *names;
    size_t n;
} ConfirmDialog;

typedef struct DirScan DirScan;
typedef struct PasteJob PasteJob;

typedef struct {
    bool open;
    float scroll;
    float max_scroll;
    FileInfo info;
    DirScan *scan;
    DirScan *selection_scan;
    size_t selection_count;
    unsigned long long selection_bytes;
    char lines[INFO_MAX_LINES][INFO_LINE_MAX];
    size_t n_lines;
} Properties;

typedef struct {
    bool open, pending;
    char path[PATH_MAX];
    PreviewWorker *worker;
    FilePreview file;
    uint64_t version;
    uint64_t first_row;
    double scroll_remainder;
    float scroll_x;
} PreviewPane;

typedef enum {
    CLIP_NONE,
    CLIP_COPY,
    CLIP_CUT,
} ClipMode;

typedef struct {
    ClipMode mode;
    char source_dir[PATH_MAX];
    char names[MAX_CLIP][256];
    size_t n;
} Clipboard;

typedef struct {
    bool active;
    bool pending;
    bool collapse_on_release;
    bool from_tree;
    char origin_path[PATH_MAX];
    double press_x, press_y;
    ptrdiff_t origin;
    char source_dir[PATH_MAX];
    char names[MAX_CLIP][256];
    size_t n;
} Drag;

typedef struct {
    char from[PATH_MAX];
    char to[PATH_MAX];
} UndoMove;

typedef struct {
    UndoMove *moves;
    size_t n;
} UndoOp;

enum { MAX_TABS = 12 };

typedef struct {
    Entry *entry;
    int score;
} FilterMatch;

typedef struct {
    Arena *arena;
    Arena owned_arena;
    char cwd[PATH_MAX];
    bool filtering;
    char filter[256];
    size_t filter_len;
    char history[MAX_HISTORY][PATH_MAX];
    int history_len;
    int history_pos;

    Entry *listing;
    size_t listing_count;
    FilterMatch *matches;
    size_t n_entries;

    size_t scroll_px;
    int cursor;
    SortMode sort;
    bool show_hidden;

} DirectoryView;

static inline Entry *view_entry(const DirectoryView *view, size_t row) {
    return view->filter_len ? view->matches[row].entry : &view->listing[row];
}

typedef struct {
    DirectoryView initial_view;
    DirectoryView *view;
    DirectoryView *other;
    bool focus_right;
    DirectoryView *tabs[MAX_TABS];
    size_t n_tabs;
    char typed[PATH_MAX];
    size_t typed_len;
    size_t typed_caret;
    bool typing;
    InputMode input_mode;
    char rename_from[PATH_MAX];
    ContextMenu menu;
    ConfirmDialog confirm;
    Properties props;
    PreviewPane preview;
    Clipboard clip;
    PasteJob *paste;
    Drag drag;
    FileSearch *search;
    size_t search_first;
    UndoOp batch;
    size_t batch_first;
    bool batch_valid;
    UndoOp undo[MAX_UNDO];
    size_t undo_n;
    double mouse_x, mouse_y;
    char status[PATH_MAX];

    bool dirty;
} App;

extern App app;

[[nodiscard]] int app_init(App *a, Arena *per_dir, const char *start);
void app_toggle_split(App *a);
void app_focus_other(App *a);
void app_transfer_other(App *a, ClipMode mode);
void app_new_tab(App *a);
void app_select_tab(App *a, size_t index);
void app_close_tab(App *a);
void app_close_tab_at(App *a, size_t index);
void app_free_tabs(App *a);
void app_enter_dir(App *a, const char *name);
void app_open_path(App *a, const char *abs_path);
void app_go_up(App *a);
void app_go_typed(App *a);
void app_back(App *a);
void app_forward(App *a);
void app_set_sort(App *a, SortMode s);
void app_toggle_hidden(App *a);
void app_refresh(App *a);
void app_auto_refresh(App *a);
void app_home(App *a);
void app_begin_typed(App *a, const char *prefix);
void app_begin_search(App *a);
void app_run_search(App *a);
void app_reveal_match(App *a, size_t index);
void app_batch_preview(App *a);
void app_begin_rename(App *a);
void app_begin_mkdir(App *a);
void app_begin_newfile(App *a);
void app_delete_targets(App *a);
bool app_capture_delete_targets(App *a, ptrdiff_t target);
void app_undo(App *a);
bool app_can_undo(const App *a);
void app_show_preview(App *a, const char *path);
void app_close_preview(App *a);
void app_preview_tick(App *a);
void app_follow_path(App *a, const char *path);
void app_show_properties(App *a);
void app_show_path_properties(App *a, const char *path);
void app_close_properties(App *a);
void app_update_selection_properties(App *a);
void app_props_tick(App *a);
bool app_props_scanning(const App *a);
void app_clipboard_set(App *a, ClipMode mode);
void app_paste(App *a);
void app_cancel_transfer(App *a);
void app_finish_transfers(App *a);
void app_paste_tick(App *a);
bool app_paste_active(const App *a);
size_t app_drag_capture(App *a, ptrdiff_t origin);
size_t app_drag_capture_path(App *a, const char *abs_path);
void app_drop_move(App *a, const char *dest_dir);
void app_restore_trash(App *a, ptrdiff_t index);
void app_trash_dir(char out[PATH_MAX]);
void app_add_drag_to_favourites(App *a);
void app_cancel_typed(App *a);
void app_typed_backspace(App *a);
void app_typed_delete(App *a);
void app_typed_move(App *a, ptrdiff_t delta);
void app_typed_home(App *a);
void app_typed_end(App *a);
void app_typed_codepoint(App *a, unsigned int codepoint);
void app_filter_begin(App *a);
void app_filter_char(App *a, unsigned int codepoint);
void app_filter_backspace(App *a);
void app_filter_clear(App *a);
void app_set_status(App *a, const char *fmt, ...);
[[nodiscard]] int app_open_file(const App *a, const char *name);

#endif
