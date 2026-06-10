#ifndef FILO_UI_APP_H
#define FILO_UI_APP_H

#include "config.h"
#include "fs/dir.h"
#include "fs/info.h"
#include "memory.h"

#include <limits.h>
#include <stddef.h>

typedef enum {
    INPUT_NONE,
    INPUT_PATH,
    INPUT_RENAME,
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
} ConfirmDialog;

typedef struct DirScan DirScan;
typedef struct PasteJob PasteJob;

typedef struct {
    bool open;
    float scroll;
    FileInfo info;
    DirScan *scan;
    char lines[INFO_MAX_LINES][INFO_LINE_MAX];
    size_t n_lines;
} Properties;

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
    char cwd[PATH_MAX];
    char typed[PATH_MAX];
    size_t typed_len;
    size_t typed_caret;
    bool typing;
    InputMode input_mode;
    char rename_from[PATH_MAX];
    ContextMenu menu;
    ConfirmDialog confirm;
    Properties props;
    Clipboard clip;
    PasteJob *paste;
    double mouse_x, mouse_y;
    char status[PATH_MAX];

    char history[MAX_HISTORY][PATH_MAX];
    int history_len;
    int history_pos;

    Entry *entries;
    size_t n_entries;

    size_t scroll_px;
    int cursor;
    SortMode sort;
    bool show_hidden;

    bool dirty;
} App;

extern App app;

[[nodiscard]] int app_init(App *a, Arena *per_dir, const char *start);
void app_enter_dir(App *a, const char *name);
void app_go_up(App *a);
void app_go_typed(App *a);
void app_back(App *a);
void app_forward(App *a);
void app_set_sort(App *a, SortMode s);
void app_toggle_hidden(App *a);
void app_refresh(App *a);
void app_home(App *a);
void app_begin_typed(App *a, const char *prefix);
void app_begin_rename(App *a);
void app_begin_mkdir(App *a);
void app_begin_newfile(App *a);
void app_delete_targets(App *a);
void app_show_properties(App *a);
void app_close_properties(App *a);
void app_props_tick(App *a);
bool app_props_scanning(const App *a);
void app_clipboard_set(App *a, ClipMode mode);
void app_paste(App *a);
void app_paste_tick(App *a);
bool app_paste_active(const App *a);
void app_cancel_typed(App *a);
void app_typed_backspace(App *a);
void app_typed_delete(App *a);
void app_typed_move(App *a, ptrdiff_t delta);
void app_typed_home(App *a);
void app_typed_end(App *a);
void app_typed_codepoint(App *a, unsigned int codepoint);
void app_set_status(App *a, const char *fmt, ...);
[[nodiscard]] int app_open_file(const App *a, const char *name);

#endif
