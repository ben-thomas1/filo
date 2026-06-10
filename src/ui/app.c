#include "ui/app.h"

#include "fs/ops.h"
#include "fs/path.h"
#include "platform/platform.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

App app;

static Arena *g_arena;

static void copy_path(char out[PATH_MAX], const char *in) {
    snprintf(out, PATH_MAX, "%s", in);
}

static int app_set_cwd(App *a, const char *path) {
    char real[PATH_MAX];
    if (path_canonical(real, path) != 0) {
        app_set_status(a, "%s: %s", path, strerror(errno));
        return -1;
    }
    if (list_dir(g_arena, real, a->sort, a->show_hidden, &a->entries, &a->n_entries) != 0) {
        app_set_status(a, "%s: %s", real, strerror(errno));
        return -1;
    }

    copy_path(a->cwd, real);
    copy_path(a->typed, real);
    a->typed_len = strlen(a->typed);
    a->typed_caret = a->typed_len;
    a->scroll_px = 0;
    a->cursor = a->n_entries > 0 ? 0 : -1;
    a->status[0] = '\0';
    a->dirty = true;
    return 0;
}

static void history_reset(App *a) {
    a->history_len = 1;
    a->history_pos = 0;
    copy_path(a->history[0], a->cwd);
}

static void history_push_current(App *a) {
    if (a->history_pos + 1 < a->history_len) {
        a->history_len = a->history_pos + 1;
    }

    if (a->history_len == MAX_HISTORY) {
        memmove(a->history[0], a->history[1], (MAX_HISTORY - 1) * PATH_MAX);
        a->history_len--;
        a->history_pos--;
    }

    a->history_pos = a->history_len;
    copy_path(a->history[a->history_pos], a->cwd);
    a->history_len++;
}

int app_init(App *a, Arena *per_dir, const char *start) {
    if (!a || !per_dir || !start) {
        errno = EINVAL;
        return -1;
    }

    *a = (App){ .cursor = -1, .sort = SORT_NAME };
    g_arena = per_dir;
    if (app_set_cwd(a, start) != 0) {
        return -1;
    }
    history_reset(a);
    return 0;
}

void app_enter_dir(App *a, const char *name) {
    if (!a || !name) {
        return;
    }

    char joined[PATH_MAX];
    path_join(joined, a->cwd, name);
    if (app_set_cwd(a, joined) == 0) {
        history_push_current(a);
    }
}

void app_go_up(App *a) {
    if (!a) {
        return;
    }

    char parent[PATH_MAX];
    path_parent(parent, a->cwd);
    if (app_set_cwd(a, parent) == 0) {
        history_push_current(a);
    }
}

static bool valid_name(const char *name) {
    return name[0] != '\0' && !strchr(name, '/') &&
           strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

static void app_commit_name(App *a) {
    if (!valid_name(a->typed)) {
        app_set_status(a, "Invalid name: %s", a->typed);
        return;
    }

    char target[PATH_MAX];
    path_join(target, a->cwd, a->typed);

    int rc;
    if (a->input_mode == INPUT_RENAME) {
        char from[PATH_MAX];
        path_join(from, a->cwd, a->rename_from);
        rc = fs_rename(from, target);
    } else if (a->input_mode == INPUT_NEWFILE) {
        rc = fs_touch(target);
    } else {
        rc = fs_mkdir(target);
    }

    if (rc != 0) {
        app_set_status(a, "%s: %s", a->typed, strerror(errno));
        return;
    }

    a->typing = false;
    a->input_mode = INPUT_NONE;
    app_refresh(a);
}

void app_go_typed(App *a) {
    if (!a) {
        return;
    }

    if (a->input_mode == INPUT_RENAME || a->input_mode == INPUT_MKDIR ||
        a->input_mode == INPUT_NEWFILE) {
        app_commit_name(a);
        return;
    }

    char norm[PATH_MAX];
    path_normalize(norm, a->typed);

    char target[PATH_MAX];
    if (norm[0] == '/') {
        copy_path(target, norm);
    } else {
        path_join(target, a->cwd, norm);
    }

    if (app_set_cwd(a, target) == 0) {
        history_push_current(a);
        a->typing = false;
        a->input_mode = INPUT_NONE;
    } else {
        a->dirty = true;
    }
}

void app_back(App *a) {
    if (!a || a->history_pos <= 0) {
        return;
    }

    int next = a->history_pos - 1;
    if (app_set_cwd(a, a->history[next]) == 0) {
        a->history_pos = next;
    }
}

void app_forward(App *a) {
    if (!a || a->history_pos + 1 >= a->history_len) {
        return;
    }

    int next = a->history_pos + 1;
    if (app_set_cwd(a, a->history[next]) == 0) {
        a->history_pos = next;
    }
}

void app_set_sort(App *a, SortMode s) {
    if (!a || a->sort == s) {
        return;
    }

    a->sort = s;
    (void)app_set_cwd(a, a->cwd);
}

void app_toggle_hidden(App *a) {
    if (!a) {
        return;
    }

    a->show_hidden = !a->show_hidden;
    (void)app_set_cwd(a, a->cwd);
}

void app_refresh(App *a) {
    if (!a) {
        return;
    }

    (void)app_set_cwd(a, a->cwd);
}

void app_home(App *a) {
    if (!a) {
        return;
    }

    const char *home = getenv("HOME");
    if (!home || home[0] == '\0') {
        app_set_status(a, "HOME is not set");
        return;
    }

    if (app_set_cwd(a, home) == 0) {
        history_push_current(a);
    }
}

void app_begin_typed(App *a, const char *prefix) {
    if (!a) {
        return;
    }

    a->typing = true;
    a->input_mode = INPUT_PATH;
    if (prefix) {
        copy_path(a->typed, prefix);
    } else {
        copy_path(a->typed, a->cwd);
    }
    a->typed_len = strlen(a->typed);
    a->typed_caret = a->typed_len;
    a->dirty = true;
}

void app_begin_rename(App *a) {
    if (!a || a->cursor < 0 || (size_t)a->cursor >= a->n_entries) {
        return;
    }

    const char *name = a->entries[a->cursor].name;
    copy_path(a->rename_from, name);
    copy_path(a->typed, name);
    a->typed_len = strlen(a->typed);
    a->typed_caret = a->typed_len;
    a->typing = true;
    a->input_mode = INPUT_RENAME;
    a->status[0] = '\0';
    a->dirty = true;
}

void app_begin_mkdir(App *a) {
    if (!a) {
        return;
    }

    a->typed[0] = '\0';
    a->typed_len = 0;
    a->typed_caret = 0;
    a->typing = true;
    a->input_mode = INPUT_MKDIR;
    a->status[0] = '\0';
    a->dirty = true;
}

void app_begin_newfile(App *a) {
    if (!a) {
        return;
    }

    a->typed[0] = '\0';
    a->typed_len = 0;
    a->typed_caret = 0;
    a->typing = true;
    a->input_mode = INPUT_NEWFILE;
    a->status[0] = '\0';
    a->dirty = true;
}

void app_delete_targets(App *a) {
    if (!a) {
        return;
    }

    size_t selected = 0;
    for (size_t i = 0; i < a->n_entries; i++) {
        selected += a->entries[i].selected ? 1u : 0u;
    }

    char err[PATH_MAX] = { 0 };
    if (selected > 0) {
        for (size_t i = 0; i < a->n_entries; i++) {
            if (!a->entries[i].selected) {
                continue;
            }
            char p[PATH_MAX];
            path_join(p, a->cwd, a->entries[i].name);
            if (fs_remove_recursive(p) != 0) {
                snprintf(err, sizeof err, "%s: %s", a->entries[i].name, strerror(errno));
                break;
            }
        }
    } else if (a->menu.target >= 0 && (size_t)a->menu.target < a->n_entries) {
        const char *name = a->entries[a->menu.target].name;
        char p[PATH_MAX];
        path_join(p, a->cwd, name);
        if (fs_remove_recursive(p) != 0) {
            snprintf(err, sizeof err, "%s: %s", name, strerror(errno));
        }
    }

    app_refresh(a);
    if (err[0]) {
        app_set_status(a, "%s", err);
    }
}

void app_cancel_typed(App *a) {
    if (!a) {
        return;
    }

    a->typing = false;
    a->input_mode = INPUT_NONE;
    copy_path(a->typed, a->cwd);
    a->typed_len = strlen(a->typed);
    a->typed_caret = a->typed_len;
    a->dirty = true;
}

void app_typed_backspace(App *a) {
    if (!a || !a->typing || a->typed_caret == 0) {
        return;
    }

    memmove(a->typed + a->typed_caret - 1, a->typed + a->typed_caret,
            a->typed_len - a->typed_caret);
    a->typed_len--;
    a->typed_caret--;
    a->typed[a->typed_len] = '\0';
    a->dirty = true;
}

void app_typed_delete(App *a) {
    if (!a || !a->typing || a->typed_caret >= a->typed_len) {
        return;
    }

    memmove(a->typed + a->typed_caret, a->typed + a->typed_caret + 1,
            a->typed_len - a->typed_caret - 1);
    a->typed_len--;
    a->typed[a->typed_len] = '\0';
    a->dirty = true;
}

void app_typed_move(App *a, ptrdiff_t delta) {
    if (!a || !a->typing) {
        return;
    }

    ptrdiff_t c = (ptrdiff_t)a->typed_caret + delta;
    if (c < 0) {
        c = 0;
    }
    if (c > (ptrdiff_t)a->typed_len) {
        c = (ptrdiff_t)a->typed_len;
    }
    a->typed_caret = (size_t)c;
    a->dirty = true;
}

void app_typed_home(App *a) {
    if (!a || !a->typing) {
        return;
    }

    a->typed_caret = 0;
    a->dirty = true;
}

void app_typed_end(App *a) {
    if (!a || !a->typing) {
        return;
    }

    a->typed_caret = a->typed_len;
    a->dirty = true;
}

void app_typed_codepoint(App *a, unsigned int codepoint) {
    if (!a || !a->typing || codepoint < 0x20 || codepoint > 0x7e ||
        a->typed_len + 1 >= PATH_MAX) {
        return;
    }

    memmove(a->typed + a->typed_caret + 1, a->typed + a->typed_caret,
            a->typed_len - a->typed_caret);
    a->typed[a->typed_caret] = (char)codepoint;
    a->typed_len++;
    a->typed_caret++;
    a->typed[a->typed_len] = '\0';
    a->dirty = true;
}

void app_set_status(App *a, const char *fmt, ...) {
    if (!a || !fmt) {
        return;
    }

    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->status, sizeof a->status, fmt, ap);
    va_end(ap);
    a->dirty = true;
}

int app_open_file(const App *a, const char *name) {
    if (!a || !name) {
        errno = EINVAL;
        return -1;
    }

    char joined[PATH_MAX];
    path_join(joined, a->cwd, name);
    int rc = platform_open_file(joined);
    if (rc != 0) {
        app_set_status((App *)a, "%s: %s", joined, strerror(errno));
    }
    return rc;
}
