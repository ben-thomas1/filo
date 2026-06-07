#ifndef FILO_UI_APP_H
#define FILO_UI_APP_H

#include "config.h"
#include "fs/dir.h"
#include "memory.h"

#include <limits.h>
#include <stddef.h>

typedef struct {
    char cwd[PATH_MAX];
    char typed[PATH_MAX];
    bool typing;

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
[[nodiscard]] int app_open_file(const App *a, const char *name);

#endif
