#include "ui/app.h"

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

void app_go_typed(App *a) {
    if (!a) {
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
    if (prefix) {
        copy_path(a->typed, prefix);
    } else {
        copy_path(a->typed, a->cwd);
    }
    a->typed_len = strlen(a->typed);
    a->dirty = true;
}

void app_cancel_typed(App *a) {
    if (!a) {
        return;
    }

    a->typing = false;
    copy_path(a->typed, a->cwd);
    a->typed_len = strlen(a->typed);
    a->dirty = true;
}

void app_typed_backspace(App *a) {
    if (!a || !a->typing || a->typed_len == 0) {
        return;
    }

    a->typed[--a->typed_len] = '\0';
    a->dirty = true;
}

void app_typed_codepoint(App *a, unsigned int codepoint) {
    if (!a || !a->typing || codepoint < 0x20 || codepoint > 0x7e ||
        a->typed_len + 1 >= PATH_MAX) {
        return;
    }

    a->typed[a->typed_len++] = (char)codepoint;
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
