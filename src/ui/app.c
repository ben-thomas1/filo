#include "ui/app.h"

#include "fs/ops.h"
#include "fs/path.h"
#include "fuzzy.h"
#include "platform/platform.h"
#include "ui/favourites.h"
#include "ui/tree.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>

App app;



static void undo_push(App *a, const UndoMove *moves, size_t n);

static void copy_path(char out[PATH_MAX], const char *in) {
    snprintf(out, PATH_MAX, "%s", in);
}

static int cmp_scored(const void *a, const void *b) {
    const FilterMatch *x = a;
    const FilterMatch *y = b;
    if (x->score != y->score) {
        return x->score < y->score ? 1 : -1;
    }
    return (x->entry > y->entry) - (x->entry < y->entry);
}

static void apply_filter(App *a) {
    DirectoryView *view = a->view;
    view->n_entries = view->listing_count;
    a->status[0] = '\0';
    if (view->filter_len && view->listing_count) {
        view->n_entries = 0;
        if (!view->matches) {
            view->matches = malloc(view->listing_count * sizeof *view->matches);
        }
        if (!view->matches) {
            app_set_status(a, "Out of memory filtering directory");
        } else {
            for (size_t i = 0; i < view->listing_count; i++) {
                Entry *entry = &view->listing[i];
                int score = fuzzy_score(entry->name, view->filter);
                if (score >= 0) {
                    view->matches[view->n_entries++] = (FilterMatch){ entry, score };
                }
            }
            qsort(view->matches, view->n_entries, sizeof *view->matches, cmp_scored);
        }
    }
    app_update_selection_properties(a);
    view->scroll_px = 0;
    view->cursor = view->n_entries ? 0 : -1;
    a->dirty = true;
}

static int load_entries(App *a) {
    DirectoryView *view = a->view;
    if (list_dir(view->arena, view->cwd, view->sort, view->show_hidden,
                 &view->listing, &view->listing_count) != 0) {
        app_set_status(a, "%s: %s", view->cwd, strerror(errno));
        return -1;
    }
    free(view->matches);
    view->matches = NULL;
    apply_filter(a);
    return 0;
}

static int app_set_cwd(App *a, const char *path) {
    char real[PATH_MAX];
    if (path_canonical(real, path) != 0) {
        app_set_status(a, "%s: %s", path, strerror(errno));
        return -1;
    }

    char saved[PATH_MAX];
    copy_path(saved, a->view->cwd);
    copy_path(a->view->cwd, real);
    if (load_entries(a) != 0) {
        copy_path(a->view->cwd, saved);
        return -1;
    }

    copy_path(a->typed, real);
    a->typed_len = strlen(a->typed);
    a->typed_caret = a->typed_len;
    return 0;
}

static void filter_changed(App *a) {
    for (size_t i = 0; i < a->view->listing_count; i++) {
        a->view->listing[i].selected = false;
    }
    apply_filter(a);
}

static void clear_filter(App *a) {
    if (!a->view->filtering) {
        return;
    }
    a->view->filtering = false;
    a->view->filter[0] = '\0';
    a->view->filter_len = 0;
    filter_changed(a);
}

static void history_reset(App *a) {
    a->view->history_len = 1;
    a->view->history_pos = 0;
    copy_path(a->view->history[0], a->view->cwd);
}

static void history_push_current(App *a) {
    if (a->view->history_pos + 1 < a->view->history_len) {
        a->view->history_len = a->view->history_pos + 1;
    }

    if (a->view->history_len == MAX_HISTORY) {
        memmove(a->view->history[0], a->view->history[1], (MAX_HISTORY - 1) * PATH_MAX);
        a->view->history_len--;
        a->view->history_pos--;
    }

    a->view->history_pos = a->view->history_len;
    copy_path(a->view->history[a->view->history_pos], a->view->cwd);
    a->view->history_len++;
}

int app_init(App *a, Arena *per_dir, const char *start) {
    if (!a || !per_dir || !start) {
        errno = EINVAL;
        return -1;
    }

    *a = (App){};
    a->view = &a->initial_view;
    a->view->cursor = -1;
    a->view->arena = per_dir;
    a->tabs[0] = a->view;
    a->n_tabs = 1;
    if (app_set_cwd(a, start) != 0) {
        return -1;
    }
    history_reset(a);
    return 0;
}

void app_select_tab(App *a, size_t index) {
    if (index >= a->n_tabs || a->view == a->tabs[index]) {
        return;
    }
    if (a->other == a->tabs[index]) {
        a->other = a->view;
        a->focus_right = !a->focus_right;
    }
    a->view = a->tabs[index];
    a->menu.open = false;
    a->drag.pending = false;
    a->drag.active = false;
    app_cancel_typed(a);
    a->dirty = true;
}

void app_new_tab(App *a) {
    if (a->n_tabs == MAX_TABS) {
        app_set_status(a, "Tab limit reached");
        return;
    }
    DirectoryView *tab = calloc(1, sizeof *tab);
    if (!tab) {
        app_set_status(a, "Out of memory");
        return;
    }
    DirectoryView *previous = a->view;
    tab->owned_arena = arena_create(PER_DIR_BYTES);
    tab->arena = &tab->owned_arena;
    tab->sort = previous->sort;
    tab->show_hidden = previous->show_hidden;
    a->view = tab;
    if (app_set_cwd(a, previous->cwd) != 0) {
        a->view = previous;
        arena_destroy(tab->arena);
        free(tab);
        return;
    }
    history_reset(a);
    a->tabs[a->n_tabs++] = tab;
    a->dirty = true;
}

static void free_tab(App *a, DirectoryView *tab) {
    free(tab->matches);
    tab->matches = NULL;
    if (tab != &a->initial_view) {
        arena_destroy(tab->arena);
        free(tab);
    }
}

void app_focus_other(App *a) {
    for (size_t i = 0; i < a->n_tabs; i++) {
        if (a->tabs[i] == a->other) {
            app_select_tab(a, i);
            break;
        }
    }
}

void app_toggle_split(App *a) {
    if (a->other) {
        a->other = NULL;
    } else {
        DirectoryView *left = a->view;
        if (a->n_tabs == 1) {
            app_new_tab(a);
            if (a->view == left) { return; }
            app_select_tab(a, 0);
        }
        for (size_t i = 0; i < a->n_tabs; i++) {
            if (a->tabs[i] != left) {
                a->other = a->tabs[i];
                break;
            }
        }
    }
    a->focus_right = false;
    a->dirty = true;
}

void app_close_tab(App *a) {
    for (size_t i = 0; i < a->n_tabs; i++) {
        if (a->tabs[i] == a->view) {
            app_close_tab_at(a, i);
            return;
        }
    }
}

void app_close_tab_at(App *a, size_t i) {
    if (a->n_tabs <= 1 || i >= a->n_tabs) {
        return;
    }
    DirectoryView *old = a->tabs[i];
    if (old == a->view) {
        app_select_tab(a, i ? i - 1 : 1);
    }
    a->n_tabs--;
    memmove(a->tabs + i, a->tabs + i + 1, (a->n_tabs - i) * sizeof *a->tabs);
    if (a->other == old) { a->other = NULL; a->focus_right = false; }
    free_tab(a, old);
    a->dirty = true;
}

void app_free_tabs(App *a) {
    preview_free(a->props.preview_worker);
    a->props.preview_worker = NULL;
    for (size_t i = 0; i < a->n_tabs; i++) {
        free_tab(a, a->tabs[i]);
    }
}

void app_enter_dir(App *a, const char *name) {
    if (!a || !name) {
        return;
    }

    clear_filter(a);
    char joined[PATH_MAX];
    path_join(joined, a->view->cwd, name);
    if (app_set_cwd(a, joined) == 0) {
        history_push_current(a);
    }
}

void app_open_path(App *a, const char *abs_path) {
    if (!a || !abs_path) {
        return;
    }

    clear_filter(a);
    if (app_set_cwd(a, abs_path) == 0) {
        history_push_current(a);
    }
}

void app_go_up(App *a) {
    if (!a) {
        return;
    }

    clear_filter(a);
    char parent[PATH_MAX];
    path_parent(parent, a->view->cwd);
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
    path_join(target, a->view->cwd, a->typed);

    int rc;
    if (a->input_mode == INPUT_RENAME) {
        if (strcmp(a->typed, a->rename_from) == 0) {
            app_cancel_typed(a);
            return;
        }
        char from[PATH_MAX];
        path_join(from, a->view->cwd, a->rename_from);
        rc = fs_rename(from, target);
        if (rc == 0) {
            UndoMove m;
            snprintf(m.from, PATH_MAX, "%s", from);
            snprintf(m.to, PATH_MAX, "%s", target);
            undo_push(a, &m, 1);
        }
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

static int cmp_batch_dst(const void *lhs, const void *rhs) {
    const UndoMove *const *x = lhs;
    const UndoMove *const *y = rhs;
    return strcmp((*x)->to, (*y)->to);
}

void app_begin_search(App *a) {
    app_cancel_typed(a);
    app_begin_typed(a,"");
    a->input_mode = INPUT_SEARCH;
    a->status[0] = 0;
}

void app_run_search(App *a) {
    search_release(a->search);
    a->search = NULL;
    a->search_first = 0;
    if (a->typed[0]) {
        a->search = search_start(a->view->cwd,a->typed,a->view->show_hidden);
        if (!a->search) { app_set_status(a,"Search: %s",strerror(errno)); }
    }
    a->dirty = true;
}

void app_reveal_match(App *a, size_t index) {
    char path[PATH_MAX], parent[PATH_MAX];
    if (!search_path(a->search,index,path)) { return; }
    path_parent(parent,path);
    app_cancel_typed(a);
    app_open_path(a,parent);
    if (strcmp(a->view->cwd,parent)) { return; }
    for (size_t i=0; i<a->view->n_entries; i++) {
        if (!strcmp(view_entry(a->view, i)->name,path_basename(path))) {
            a->view->cursor = (int)i;
            view_entry(a->view, i)->selected = true;
            a->view->scroll_px = i*40;
            if (a->props.open) { app_show_path_properties(a,path); }
            return;
        }
    }
    app_set_status(a,"Result disappeared: %s",path);
}

void app_batch_preview(App *a) {
    if (a->input_mode != INPUT_BATCH) { return; }
    a->status[0] = 0;
    a->batch_valid = false;
    const char *sep = strchr(a->typed, '/');
    const char *hash = strchr(a->typed, '#');
    if ((sep && (sep == a->typed || strchr(sep + 1, '/'))) || (!sep && !hash)) {
        app_set_status(a, "Use find/replacement or a numbered pattern such as photo-###");
        return;
    }
    char find[PATH_MAX];
    if (sep) {
        size_t n = (size_t)(sep - a->typed);
        memcpy(find, a->typed, n);
        find[n] = 0;
    }
    UndoMove **order = malloc(a->batch.n * sizeof *order);
    if (!order) { app_set_status(a, "Out of memory"); return; }
    bool valid = true;
    for (size_t i = 0; i < a->batch.n; i++) {
        UndoMove *m = &a->batch.moves[i];
        const char *old = path_basename(m->from);
        char name[NAME_MAX + 1];
        int len;
        if (sep) {
            const char *at = strstr(old, find);
            len = at ? snprintf(name, sizeof name, "%.*s%s%s", (int)(at-old), old,
                                sep+1, at + strlen(find)) : snprintf(name, sizeof name, "%s", old);
        } else {
            size_t digits = strspn(hash, "#");
            const char *ext = strrchr(old, '.');
            len = snprintf(name, sizeof name, "%.*s%0*zu%s%s", (int)(hash-a->typed), a->typed,
                           (int)digits, i+1, hash+digits, ext && ext != old ? ext : "");
        }
        char parent[PATH_MAX];
        path_parent(parent, m->from);
        m->to[0] = 0;
        if (len <= 0 || (size_t)len >= sizeof name || !valid_name(name) ||
            snprintf(m->to, sizeof m->to, "%s%s%s", parent, !strcmp(parent,"/") ? "" : "/", name) >= PATH_MAX) {
            valid = false;
            m->to[0] = 0;
            app_set_status(a, "Invalid destination for %s", old);
        } else if (strcmp(m->to, m->from)) {
            struct stat st;
            if (lstat(m->to, &st) == 0 || errno != ENOENT) {
                valid = false;
                app_set_status(a, "Destination occupied: %s", name);
            }
        }
        order[i] = m;
    }
    qsort(order, a->batch.n, sizeof *order, cmp_batch_dst);
    for (size_t i = 1; i < a->batch.n; i++) {
        if (!strcmp(order[i-1]->to, order[i]->to)) {
            valid = false;
            app_set_status(a, "Duplicate destination: %s", path_basename(order[i]->to));
        }
    }
    free(order);
    a->batch_valid = valid;
}

static void apply_batch(App *a) {
    app_batch_preview(a);
    if (!a->batch_valid) { return; }
    size_t changed = 0;
    int err = 0;
    for (size_t i = 0; i < a->batch.n; i++) {
        UndoMove *m = &a->batch.moves[i];
        if (!strcmp(m->from, m->to)) { continue; }
        if (fs_rename(m->from, m->to) != 0) { err = errno; break; }
        a->batch.moves[changed++] = *m;
    }
    if (err) {
        size_t pending = 0;
        for (size_t i = 0; i < changed; i++) {
            UndoMove *m = &a->batch.moves[i];
            if (fs_rename(m->to, m->from) != 0) { a->batch.moves[pending++] = *m; }
        }
        changed = pending;
    }
    undo_push(a, a->batch.moves, changed);
    app_cancel_typed(a);
    app_refresh(a);
    if (err) { app_set_status(a, "Batch rename failed: %s (%zu changes remain)", strerror(err), changed); }
    else { app_set_status(a, "Renamed %zu items", changed); }
}

void app_go_typed(App *a) {
    if (!a) {
        return;
    }

    if (a->input_mode == INPUT_SEARCH) { app_run_search(a); return; }
    if (a->input_mode == INPUT_BATCH) { apply_batch(a); return; }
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
        path_join(target, a->view->cwd, norm);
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
    if (!a || a->view->history_pos <= 0) {
        return;
    }

    clear_filter(a);
    int next = a->view->history_pos - 1;
    if (app_set_cwd(a, a->view->history[next]) == 0) {
        a->view->history_pos = next;
    }
}

void app_forward(App *a) {
    if (!a || a->view->history_pos + 1 >= a->view->history_len) {
        return;
    }

    clear_filter(a);
    int next = a->view->history_pos + 1;
    if (app_set_cwd(a, a->view->history[next]) == 0) {
        a->view->history_pos = next;
    }
}

void app_set_sort(App *a, SortMode s) {
    if (!a || a->view->sort == s) {
        return;
    }

    a->view->sort = s;
    (void)app_set_cwd(a, a->view->cwd);
}

void app_toggle_hidden(App *a) {
    if (!a) {
        return;
    }

    a->view->show_hidden = !a->view->show_hidden;
    (void)app_set_cwd(a, a->view->cwd);
}

void app_refresh(App *a) {
    if (!a) {
        return;
    }

    (void)load_entries(a);
}

void app_auto_refresh(App *a) {
    if (!a) {
        return;
    }

    char keep[256] = { 0 };
    if (a->view->cursor >= 0 && (size_t)a->view->cursor < a->view->n_entries) {
        snprintf(keep, sizeof keep, "%s", view_entry(a->view, a->view->cursor)->name);
    }
    size_t scroll = a->view->scroll_px;

    if (load_entries(a) != 0) {
        return;
    }

    if (keep[0]) {
        for (size_t i = 0; i < a->view->n_entries; i++) {
            if (strcmp(view_entry(a->view, i)->name, keep) == 0) {
                a->view->cursor = (int)i;
                break;
            }
        }
    }
    a->view->scroll_px = scroll;
}

void app_filter_begin(App *a) {
    if (!a) {
        return;
    }
    a->view->filtering = true;
    a->view->filter[0] = '\0';
    a->view->filter_len = 0;
    filter_changed(a);
}

void app_filter_char(App *a, unsigned int codepoint) {
    if (!a || !a->view->filtering || codepoint < 0x20 || codepoint > 0x7e ||
        a->view->filter_len + 1 >= sizeof a->view->filter) {
        return;
    }
    a->view->filter[a->view->filter_len++] = (char)codepoint;
    a->view->filter[a->view->filter_len] = '\0';
    filter_changed(a);
}

void app_filter_backspace(App *a) {
    if (!a || !a->view->filtering || a->view->filter_len == 0) {
        return;
    }
    a->view->filter[--a->view->filter_len] = '\0';
    filter_changed(a);
}

void app_filter_clear(App *a) {
    if (!a) {
        return;
    }
    clear_filter(a);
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

    clear_filter(a);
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
        copy_path(a->typed, a->view->cwd);
    }
    a->typed_len = strlen(a->typed);
    a->typed_caret = a->typed_len;
    a->dirty = true;
}

void app_begin_rename(App *a) {
    if (!a || a->view->cursor < 0 || (size_t)a->view->cursor >= a->view->n_entries) {
        return;
    }

    size_t n = 0;
    for (size_t i = 0; i < a->view->n_entries; i++) { n += view_entry(a->view, i)->selected; }
    if (n > 1) {
        a->batch.moves = calloc(n, sizeof *a->batch.moves);
        if (!a->batch.moves) { app_set_status(a, "Out of memory"); return; }
        a->batch.n = 0;
        for (size_t i = 0; i < a->view->n_entries; i++) {
            if (view_entry(a->view, i)->selected) {
                path_join(a->batch.moves[a->batch.n++].from, a->view->cwd, view_entry(a->view, i)->name);
            }
        }
        app_begin_typed(a, "");
        a->input_mode = INPUT_BATCH;
        a->batch_first = 0;
        app_batch_preview(a);
        return;
    }
    const char *name = view_entry(a->view, a->view->cursor)->name;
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

static void resolve_trash_dir(char out[PATH_MAX]) {
    const char *o = getenv("FILO_TRASH_DIR");
    if (o && o[0]) {
        snprintf(out, PATH_MAX, "%s", o);
        return;
    }
    const char *xdg = getenv("XDG_DATA_HOME");
    if (xdg && xdg[0]) {
        snprintf(out, PATH_MAX, "%s/filo/trash", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(out, PATH_MAX, "%s/.local/share/filo/trash", home);
        return;
    }
    snprintf(out, PATH_MAX, "/tmp/filo-trash");
}

void app_trash_dir(char out[PATH_MAX]) {
    resolve_trash_dir(out);
}

void app_add_drag_to_favourites(App *a) {
    if (!a) {
        return;
    }
    size_t added = 0;
    for (size_t i = 0; i < a->drag.n; i++) {
        char p[PATH_MAX];
        path_join(p, a->drag.source_dir, a->drag.names[i]);
        struct stat st;
        if (lstat(p, &st) == 0 && S_ISDIR(st.st_mode)) {
            favourites_add(&favourites, p);
            added++;
        }
    }
    if (added) {
        app_set_status(a, "Added %zu to favourites", added);
    }
}

static void undo_push(App *a, const UndoMove *moves, size_t n) {
    if (!a || n == 0) {
        return;
    }
    UndoMove *copy = malloc(n * sizeof *copy);
    if (!copy) {
        return;
    }
    memcpy(copy, moves, n * sizeof *copy);

    if (a->undo_n == MAX_UNDO) {
        free(a->undo[0].moves);
        memmove(&a->undo[0], &a->undo[1], (MAX_UNDO - 1) * sizeof(UndoOp));
        a->undo_n--;
    }
    a->undo[a->undo_n].moves = copy;
    a->undo[a->undo_n].n = n;
    a->undo_n++;
}

bool app_can_undo(const App *a) {
    return a && a->undo_n > 0;
}

static int trash_record_path(const char *trash, const char *name, char path[PATH_MAX]) {
    if (snprintf(path, PATH_MAX, "%s.info/%s", trash, name) >= PATH_MAX) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

void app_restore_trash(App *a, ptrdiff_t index) {
    char trash[PATH_MAX], record[PATH_MAX];
    resolve_trash_dir(trash);
    if (index < 0 || (size_t)index >= a->view->n_entries) { return; }
    const char *name = view_entry(a->view, index)->name;
    if (trash_record_path(trash, name, record) != 0) { goto fail; }
    FILE *file = fopen(record, "rb");
    if (!file) { goto fail; }
    char original[PATH_MAX];
    size_t n = fread(original, 1, sizeof original, file);
    bool valid = !ferror(file) && n > 1 && n < sizeof original &&
                 original[0] == '/' && !memchr(original, 0, n);
    fclose(file);
    if (!valid) { errno = EINVAL; goto fail; }
    original[n] = 0;
    char parent[PATH_MAX], dest[PATH_MAX], src[PATH_MAX];
    path_parent(parent, original);
    if (fs_mkdirs(parent) != 0) { goto fail; }
    fs_unique_path(parent, path_basename(original), dest);
    path_join(src, trash, name);
    if (fs_move(src, dest) != 0) { goto fail; }
    unlink(record);
    for (size_t i = a->undo_n; i-- > 0;) {
        UndoOp *op = &a->undo[i];
        for (size_t k = 0; k < op->n; k++) {
            if (!strcmp(op->moves[k].to, src) && !strcmp(op->moves[k].from, original)) {
                memmove(op->moves + k, op->moves + k + 1, (--op->n - k) * sizeof *op->moves);
                if (!op->n) {
                    free(op->moves);
                    memmove(op, op + 1, (--a->undo_n - i) * sizeof *op);
                }
                goto restored;
            }
        }
    }
restored:
    app_refresh(a);
    app_set_status(a, "Restored to %s", dest);
    return;
fail:
    app_set_status(a, "Restore: %s", strerror(errno));
}

void app_undo(App *a) {
    if (!a || a->undo_n == 0) {
        app_set_status(a, "Nothing to undo");
        return;
    }

    UndoOp op = a->undo[--a->undo_n];
    char err[PATH_MAX] = { 0 };

    for (size_t i = 0; i < op.n; i++) {
        const char *from = op.moves[i].from;  // original location
        const char *to = op.moves[i].to;      // where the op put it

        char dest[PATH_MAX];
        struct stat st;
        if (lstat(from, &st) == 0) {
            char parent[PATH_MAX];
            path_parent(parent, from);
            fs_unique_path(parent, path_basename(from), dest);
        } else {
            snprintf(dest, sizeof dest, "%s", from);
        }

        if (fs_move(to, dest) != 0) {
            if (!err[0]) { snprintf(err, sizeof err, "%s", strerror(errno)); }
        } else {
            char parent[PATH_MAX], trash[PATH_MAX], record[PATH_MAX];
            path_parent(parent, to);
            resolve_trash_dir(trash);
            if (!strcmp(parent, trash) && trash_record_path(trash, path_basename(to), record) == 0) {
                unlink(record);
            }
        }
    }

    free(op.moves);
    app_refresh(a);
    tree_refresh(&tree, a->view->show_hidden);
    if (err[0]) {
        app_set_status(a, "Undo: %s", err);
    } else {
        app_set_status(a, "Undid %zu item%s", op.n, op.n == 1 ? "" : "s");
    }
}

static void trash_one(const char *dir, const char *trash, const char *name, UndoMove *moves,
                      size_t *nm, char err[PATH_MAX]) {
    char from[PATH_MAX];
    char dst[PATH_MAX];
    path_join(from, dir, name);
    fs_unique_path(trash, name, dst);
    char record[PATH_MAX];
    if (trash_record_path(trash, path_basename(dst), record) != 0) { goto fail; }
    int fd = open(record, O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (fd < 0) { goto fail; }
    size_t len = strlen(from);
    bool written = write(fd, from, len) == (ssize_t)len;
    if (close(fd) != 0 || !written || fs_move(from, dst) != 0) {
        int saved = errno;
        unlink(record);
        errno = saved;
        goto fail;
    }
    {
        snprintf(moves[*nm].from, PATH_MAX, "%s", from);
        snprintf(moves[*nm].to, PATH_MAX, "%s", dst);
        (*nm)++;
    }
    return;
fail:
    if (!err[0]) {
        snprintf(err, PATH_MAX, "%s: %s", name, strerror(errno));
    }
}

bool app_capture_delete_targets(App *a, ptrdiff_t target) {
    ConfirmDialog *dialog = &a->confirm;
    free(dialog->names);
    *dialog = (ConfirmDialog){};
    size_t selected = 0;
    size_t bytes = 0;
    for (size_t i = 0; i < a->view->n_entries; i++) {
        if (view_entry(a->view, i)->selected) {
            selected++;
            bytes += strlen(view_entry(a->view, i)->name) + 1;
        }
    }

    if (!selected && (target < 0 || (size_t)target >= a->view->n_entries)) {
        return false;
    }
    if (!selected) {
        bytes = strlen(view_entry(a->view, target)->name) + 1;
    }
    dialog->names = malloc(bytes);
    if (!dialog->names) {
        app_set_status(a, "Out of memory");
        return false;
    }
    copy_path(dialog->source_dir, a->view->cwd);
    if (selected) {
        char *next = dialog->names;
        for (size_t i = 0; i < a->view->n_entries; i++) {
            if (view_entry(a->view, i)->selected) {
                next = stpcpy(next, view_entry(a->view, i)->name) + 1;
            }
        }
        dialog->n = selected;
    } else {
        memcpy(dialog->names, view_entry(a->view, target)->name, bytes);
        dialog->n = 1;
    }
    return true;
}

void app_delete_targets(App *a) {
    if (!a || (!a->confirm.names && !app_capture_delete_targets(a, a->menu.target))) {
        return;
    }
    ConfirmDialog targets = a->confirm;
    a->confirm = (ConfirmDialog){};
    char trash[PATH_MAX];
    resolve_trash_dir(trash);
    char info_dir[PATH_MAX];
    if (snprintf(info_dir, sizeof info_dir, "%s.info", trash) >= PATH_MAX || fs_mkdirs(trash) != 0 ||
        (mkdir(info_dir, 0700) != 0 && errno != EEXIST)) {
        app_set_status(a, "trash: %s", strerror(errno));
        free(targets.names);
        return;
    }
    UndoMove *moves = malloc(targets.n * sizeof *moves);
    if (!moves) {
        free(targets.names);
        app_set_status(a, "Out of memory");
        return;
    }

    size_t nm = 0;
    char err[PATH_MAX] = { 0 };
    const char *name = targets.names;
    for (size_t i = 0; i < targets.n; i++) {
        trash_one(targets.source_dir, trash, name, moves, &nm, err);
        name += strlen(name) + 1;
    }
    free(targets.names);

    undo_push(a, moves, nm);
    free(moves);

    app_refresh(a);
    tree_refresh(&tree, a->view->show_hidden);
    if (err[0]) {
        app_set_status(a, "%s", err);
    } else {
        app_set_status(a, "Moved %zu item%s to Trash", nm, nm == 1 ? "" : "s");
    }
}

struct DirScan {
    atomic_int refs;
    atomic_ullong total_bytes;
    atomic_ullong file_count;
    atomic_ullong dir_count;
    atomic_bool done;
    atomic_bool cancel;
    size_t n_roots;
    char roots[][PATH_MAX];
};

static void scan_unref(DirScan *s) {
    if (atomic_fetch_sub(&s->refs, 1) == 1) {
        free(s);
    }
}

static void scan_walk(const char *path, DirScan *s) {
    if (atomic_load(&s->cancel)) {
        return;
    }

    DIR *d = opendir(path);
    if (!d) {
        return;  // skip unreadable dirs (e.g. EACCES), keep partial totals
    }

    struct dirent *e;
    while ((e = readdir(d))) {
        if (atomic_load(&s->cancel)) {
            break;
        }
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }

        char child[PATH_MAX];
        path_join(child, path, e->d_name);

        struct stat cst;
        if (lstat(child, &cst) != 0) {
            continue;
        }

        if (S_ISDIR(cst.st_mode)) {
            atomic_fetch_add(&s->dir_count, 1);
            scan_walk(child, s);
        } else {
            atomic_fetch_add(&s->file_count, 1);
            atomic_fetch_add(&s->total_bytes, (unsigned long long)cst.st_size);
        }
    }

    closedir(d);
}

static void *scan_thread(void *arg) {
    DirScan *s = arg;
    for (size_t i = 0; i < s->n_roots && !atomic_load(&s->cancel); i++) {
        scan_walk(s->roots[i], s);
    }
    atomic_store(&s->done, true);
    scan_unref(s);
    return NULL;
}

static void abandon_scan(DirScan **slot) {
    if (*slot) {
        atomic_store(&(*slot)->cancel, true);
        scan_unref(*slot);
        *slot = NULL;
    }
}

static DirScan *start_scan(App *a, const char *path, size_t directories, unsigned long long bytes) {
    DirScan *s = calloc(1, sizeof *s + directories * sizeof *s->roots);
    if (!s) {
        app_set_status(a, "Cannot allocate directory scan");
        return NULL;
    }

    atomic_init(&s->refs, 2);  // one for app, one for the worker
    atomic_init(&s->total_bytes, bytes);
    atomic_init(&s->file_count, 0);
    atomic_init(&s->dir_count, 0);
    atomic_init(&s->done, false);
    atomic_init(&s->cancel, false);
    if (path) {
        snprintf(s->roots[0], PATH_MAX, "%s", path);
        s->n_roots = 1;
    } else {
        for (size_t i = 0; i < a->view->n_entries; i++) {
            Entry *entry = view_entry(a->view, i);
            if (entry->selected && S_ISDIR(entry->mode)) {
                path_join(s->roots[s->n_roots++], a->view->cwd, entry->name);
            }
        }
    }

    pthread_t tid;
    if (pthread_create(&tid, NULL, scan_thread, s) != 0) {
        app_set_status(a, "Cannot start directory scan");
        free(s);
        return NULL;
    }
    pthread_detach(tid);
    return s;
}

void app_update_selection_properties(App *a) {
    abandon_scan(&a->props.selection_scan);
    a->props.selection_count = 0;
    a->props.selection_bytes = 0;
    if (!a->props.open) { return; }
    size_t dirs = 0;
    for (size_t i = 0; i < a->view->n_entries; i++) {
        Entry *e = view_entry(a->view, i);
        if (!e->selected) { continue; }
        a->props.selection_count++;
        if (S_ISDIR(e->mode)) { dirs++; }
        else { a->props.selection_bytes += (unsigned long long)e->size; }
    }
    if (a->props.selection_count > 1 && dirs) {
        a->props.selection_scan = start_scan(a, NULL, dirs, a->props.selection_bytes);
    }
}

void app_show_properties(App *a) {
    if (!a) {
        return;
    }

    ptrdiff_t target = a->menu.target;
    if (target < 0 || (size_t)target >= a->view->n_entries) {
        target = a->view->cursor;
    }
    if (target < 0 || (size_t)target >= a->view->n_entries) {
        return;
    }

    char p[PATH_MAX];
    path_join(p, a->view->cwd, view_entry(a->view, target)->name);
    app_show_path_properties(a, p);
    app_update_selection_properties(a);
}

void app_show_path_properties(App *a, const char *path) {
    abandon_scan(&a->props.selection_scan);
    a->props.selection_count = 0;
    if (a->props.open && a->props.scan && strcmp(a->props.info.path, path) == 0) {
        return;
    }
    abandon_scan(&a->props.scan);
    free(a->props.preview.rgba);
    a->props.preview = (FilePreview){};
    a->props.preview_pending = false;
    preview_request(a->props.preview_worker, NULL);
    FileInfo fi;
    if (fs_collect_info(path, &fi) != 0) {
        a->props.info = fi;
        snprintf(a->props.lines[0], INFO_LINE_MAX, "%s", path);
        snprintf(a->props.lines[1], INFO_LINE_MAX, "%s", strerror(errno));
        a->props.n_lines = 2;
    } else {
        a->props.info = fi;
        if (fi.kind == FI_FILE) {
            if (!a->props.preview_worker) { a->props.preview_worker = preview_start(); }
            preview_request(a->props.preview_worker, path);
            a->props.preview_pending = a->props.preview_worker != NULL;
        }
        if (fi.kind == FI_DIR) {
            a->props.scan = start_scan(a, path, 1, 0);
        }
        a->props.n_lines = fs_format_info(&a->props.info, a->props.lines, INFO_MAX_LINES);
    }
    a->props.scroll = 0.0f;
    a->props.max_scroll = 0.0f;
    a->props.open = true;
    a->dirty = true;
}

void app_close_properties(App *a) {
    if (!a) {
        return;
    }

    abandon_scan(&a->props.scan);
    abandon_scan(&a->props.selection_scan);
    preview_request(a->props.preview_worker, NULL);
    free(a->props.preview.rgba);
    a->props.preview = (FilePreview){};
    a->props.preview_pending = false;
    a->props.open = false;
    a->dirty = true;
}

void app_props_tick(App *a) {
    if (!a || !a->props.open) { return; }
    if (a->props.preview_pending && preview_take(a->props.preview_worker, &a->props.preview)) {
        a->props.preview_pending = false;
        a->props.preview_version++;
        char *p = a->props.preview.text;
        if (*p) {
            size_t first = a->props.n_lines;
            size_t count = 0;
            char excerpt[12][INFO_LINE_MAX];
            while (*p && count < 12) {
                size_t n = strcspn(p,"\n");
                if (n >= INFO_LINE_MAX) { n = INFO_LINE_MAX - 1; }
                memcpy(excerpt[count],p,n);
                excerpt[count++][n] = 0;
                p += n;
                if (*p == '\n') { p++; }
            }
            if (first + count < INFO_MAX_LINES) {
                memmove(a->props.lines + count,a->props.lines,first * INFO_LINE_MAX);
                memcpy(a->props.lines,excerpt,count * INFO_LINE_MAX);
                a->props.n_lines += count;
            }
        }
    }
    DirScan *selection = a->props.selection_scan;
    if (selection) {
        bool done = atomic_load(&selection->done);
        a->props.selection_bytes = atomic_load(&selection->total_bytes);
        if (done) {
            a->props.selection_scan = NULL;
            scan_unref(selection);
        }
    }
    if (!a->props.scan) {
        return;
    }

    DirScan *s = a->props.scan;
    bool done = atomic_load(&s->done);
    a->props.info.u.dir.file_count = atomic_load(&s->file_count);
    a->props.info.u.dir.dir_count = atomic_load(&s->dir_count);
    a->props.info.u.dir.total_bytes = atomic_load(&s->total_bytes);
    a->props.info.u.dir.scanned = done;
    a->props.n_lines = fs_format_info(&a->props.info, a->props.lines, INFO_MAX_LINES);
    if (done) {
        a->props.scan = NULL;
        scan_unref(s);
    }
}

bool app_props_scanning(const App *a) {
    return a && a->props.open && (a->props.scan || a->props.selection_scan || a->props.preview_pending);
}

void app_clipboard_set(App *a, ClipMode mode) {
    if (!a || mode == CLIP_NONE) {
        return;
    }

    a->clip.n = 0;
    snprintf(a->clip.source_dir, sizeof a->clip.source_dir, "%s", a->view->cwd);

    size_t selected = 0;
    for (size_t i = 0; i < a->view->n_entries; i++) {
        selected += view_entry(a->view, i)->selected ? 1u : 0u;
    }

    if (selected > 0) {
        for (size_t i = 0; i < a->view->n_entries && a->clip.n < MAX_CLIP; i++) {
            if (view_entry(a->view, i)->selected) {
                snprintf(a->clip.names[a->clip.n++], 256, "%s", view_entry(a->view, i)->name);
            }
        }
    } else if (a->view->cursor >= 0 && (size_t)a->view->cursor < a->view->n_entries) {
        snprintf(a->clip.names[a->clip.n++], 256, "%s", view_entry(a->view, a->view->cursor)->name);
    }

    if (a->clip.n == 0) {
        a->clip.mode = CLIP_NONE;
        return;
    }

    a->clip.mode = mode;
    app_set_status(a, "%s %zu item%s", mode == CLIP_CUT ? "Cut" : "Copied",
                   a->clip.n, a->clip.n == 1 ? "" : "s");
    a->dirty = true;
}

struct PasteJob {
    TransferProgress progress;
    struct timespec started;
    atomic_int refs;
    atomic_bool done;
    atomic_ullong done_count;
    atomic_int err_no;
    char err_name[256];
    size_t n;
    ClipMode mode;
    bool consume_clip;
    char source_dir[PATH_MAX];
    char dest_dir[PATH_MAX];
    char names[MAX_CLIP][256];
    char dest_names[MAX_CLIP][256];  // unique dest basename per moved item (cut only)
};

static void paste_unref(PasteJob *j) {
    if (atomic_fetch_sub(&j->refs, 1) == 1) {
        pthread_mutex_destroy(&j->progress.lock);
        free(j);
    }
}

static bool path_within(const char *inner, const char *outer) {
    size_t n = strlen(outer);
    if (strncmp(inner, outer, n) != 0) {
        return false;
    }
    return inner[n] == '\0' || inner[n] == '/';
}

static void *paste_thread(void *arg) {
    PasteJob *j = arg;
    bool same_dir = strcmp(j->source_dir, j->dest_dir) == 0;

    for (size_t i = 0; i < j->n; i++) {
        if (atomic_load(&j->progress.cancel)) {
            break;
        }

        char src[PATH_MAX];
        path_join(src, j->source_dir, j->names[i]);

        if (j->mode == CLIP_CUT) {
            if (same_dir) {
                atomic_fetch_add(&j->done_count, 1);
                continue;  // moving within the same dir is a no-op
            }
            if (path_within(j->dest_dir, src)) {
                if (atomic_load(&j->err_no) == 0) {
                    snprintf(j->err_name, sizeof j->err_name, "%s", j->names[i]);
                    atomic_store(&j->err_no, EINVAL);  // into itself/descendant
                }
                atomic_fetch_add(&j->done_count, 1);
                continue;
            }
        }

        char dst[PATH_MAX];
        fs_unique_path(j->dest_dir, j->names[i], dst);

        int rc = fs_transfer(src, dst, j->mode == CLIP_CUT, &j->progress);
        if (rc != 0) {
            if (atomic_load(&j->err_no) == 0) {
                snprintf(j->err_name, sizeof j->err_name, "%s", j->names[i]);
                atomic_store(&j->err_no, errno);
            }
        } else if (j->mode == CLIP_CUT) {
            snprintf(j->dest_names[i], 256, "%s", path_basename(dst));
        }
        atomic_fetch_add(&j->done_count, 1);
    }

    atomic_store(&j->done, true);
    paste_unref(j);
    return NULL;
}

static void start_paste_job(App *a, const char *src_dir, const char *dest_dir,
                            char names[][256], size_t n, ClipMode mode, bool consume_clip) {
    PasteJob *j = calloc(1, sizeof *j);
    if (!j) {
        app_set_status(a, "Out of memory");
        return;
    }

    atomic_init(&j->refs, 2);
    atomic_init(&j->done, false);
    atomic_init(&j->progress.cancel, false);
    atomic_init(&j->progress.bytes, 0);
    if (pthread_mutex_init(&j->progress.lock, NULL) != 0) {
        free(j);
        app_set_status(a, "Cannot initialize transfer");
        return;
    }
    clock_gettime(CLOCK_MONOTONIC, &j->started);
    atomic_init(&j->done_count, 0);
    atomic_init(&j->err_no, 0);
    j->n = n;
    j->mode = mode;
    j->consume_clip = consume_clip;
    snprintf(j->source_dir, sizeof j->source_dir, "%s", src_dir);
    snprintf(j->dest_dir, sizeof j->dest_dir, "%s", dest_dir);
    for (size_t i = 0; i < n; i++) {
        snprintf(j->names[i], 256, "%s", names[i]);
    }

    pthread_t tid;
    if (pthread_create(&tid, NULL, paste_thread, j) != 0) {
        pthread_mutex_destroy(&j->progress.lock);
        free(j);
        app_set_status(a, "Cannot start operation");
        return;
    }
    pthread_detach(tid);
    a->paste = j;
    a->dirty = true;
}

void app_paste(App *a) {
    if (!a) {
        return;
    }
    if (a->clip.mode == CLIP_NONE || a->clip.n == 0) {
        app_set_status(a, "Clipboard is empty");
        return;
    }
    if (a->paste) {
        app_set_status(a, "Paste already in progress");
        return;
    }

    start_paste_job(a, a->clip.source_dir, a->view->cwd, a->clip.names, a->clip.n,
                    a->clip.mode, a->clip.mode == CLIP_CUT);
}

void app_transfer_other(App *a, ClipMode mode) {
    if (!a->other || a->paste) { return; }
    size_t n = app_drag_capture(a, a->view->cursor);
    if (n) {
        start_paste_job(a, a->view->cwd, a->other->cwd, a->drag.names, n, mode, false);
    }
}

void app_cancel_transfer(App *a) {
    if (a->paste) { atomic_store(&a->paste->progress.cancel, true); }
}

void app_finish_transfers(App *a) {
    app_cancel_transfer(a);
    while (app_paste_active(a)) {
        struct timespec delay = { .tv_nsec = 1000000 };
        nanosleep(&delay, NULL);
    }
    app_paste_tick(a);
}

void app_paste_tick(App *a) {
    if (!a || !a->paste) {
        return;
    }

    PasteJob *j = a->paste;
    if (!atomic_load(&j->done)) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        double seconds = (double)(now.tv_sec - j->started.tv_sec) + (double)(now.tv_nsec - j->started.tv_nsec) * 1e-9;
        unsigned long long bytes = atomic_load(&j->progress.bytes);
        pthread_mutex_lock(&j->progress.lock);
        app_set_status(a, "Esc to cancel | %llu B | %.1f MiB/s | %llu/%zu | %s", bytes,
                       seconds > 0 ? (double)bytes / 1048576.0 / seconds : 0,
                       (unsigned long long)atomic_load(&j->done_count), j->n, path_basename(j->progress.current));
        pthread_mutex_unlock(&j->progress.lock);
        return;
    }

    bool canceled = atomic_load(&j->progress.cancel);
    bool consume_clip = j->consume_clip && !canceled;
    ClipMode mode = j->mode;
    int en = atomic_load(&j->err_no);
    char err_name[256];
    snprintf(err_name, sizeof err_name, "%s", j->err_name);
    size_t n = j->n;

    if (mode == CLIP_CUT) {
        UndoMove *mv = malloc(j->n * sizeof *mv);
        if (mv) {
            size_t mn = 0;
            for (size_t i = 0; i < j->n; i++) {
                if (j->dest_names[i][0] == '\0') {
                    continue;  // skipped, copied, or failed
                }
                path_join(mv[mn].from, j->source_dir, j->names[i]);
                path_join(mv[mn].to, j->dest_dir, j->dest_names[i]);
                mn++;
            }
            undo_push(a, mv, mn);
            free(mv);
        }
    }

    if (a->other && (strcmp(j->dest_dir, a->other->cwd) == 0 ||
                     strcmp(j->source_dir, a->other->cwd) == 0)) {
        DirectoryView *focused = a->view;
        a->view = a->other;
        app_auto_refresh(a);
        a->view = focused;
    }
    a->paste = NULL;
    paste_unref(j);

    app_refresh(a);
    tree_refresh(&tree, a->view->show_hidden);
    if (canceled) {
        app_set_status(a, "Transfer canceled");
    } else if (en != 0) {
        app_set_status(a, "%s: %s", err_name, strerror(en));
    } else {
        app_set_status(a, "%s %zu item%s", mode == CLIP_COPY ? "Copied" : "Moved",
                       n, n == 1 ? "" : "s");
    }
    if (consume_clip) {
        a->clip.mode = CLIP_NONE;
    }
}

bool app_paste_active(const App *a) {
    return a && a->paste && !atomic_load(&a->paste->done);
}

size_t app_drag_capture(App *a, ptrdiff_t origin) {
    if (!a) {
        return 0;
    }

    a->drag.n = 0;
    snprintf(a->drag.source_dir, sizeof a->drag.source_dir, "%s", a->view->cwd);

    size_t selected = 0;
    for (size_t i = 0; i < a->view->n_entries; i++) {
        selected += view_entry(a->view, i)->selected ? 1u : 0u;
    }

    if (selected > 0) {
        for (size_t i = 0; i < a->view->n_entries && a->drag.n < MAX_CLIP; i++) {
            if (view_entry(a->view, i)->selected) {
                snprintf(a->drag.names[a->drag.n++], 256, "%s", view_entry(a->view, i)->name);
            }
        }
    } else if (origin >= 0 && (size_t)origin < a->view->n_entries) {
        snprintf(a->drag.names[a->drag.n++], 256, "%s", view_entry(a->view, origin)->name);
    }

    return a->drag.n;
}

size_t app_drag_capture_path(App *a, const char *abs_path) {
    if (!a || !abs_path || strcmp(abs_path, "/") == 0) {
        return 0;
    }

    const char *base = path_basename(abs_path);
    if (base[0] == '\0') {
        return 0;
    }

    path_parent(a->drag.source_dir, abs_path);
    snprintf(a->drag.names[0], 256, "%s", base);
    a->drag.n = 1;
    return 1;
}

void app_drop_move(App *a, const char *dest_dir) {
    if (!a || a->drag.n == 0 || !dest_dir) {
        return;
    }
    if (a->paste) {
        app_set_status(a, "Operation already in progress");
        return;
    }
    if (strcmp(a->drag.source_dir, dest_dir) == 0) {
        return;  // dropped back into the same directory
    }

    start_paste_job(a, a->drag.source_dir, dest_dir, a->drag.names, a->drag.n,
                    CLIP_CUT, false);
}

void app_cancel_typed(App *a) {
    if (!a) { return; }
    search_release(a->search);
    a->search = NULL;
    free(a->batch.moves);
    a->batch = (UndoOp){};

    a->typing = false;
    a->input_mode = INPUT_NONE;
    copy_path(a->typed, a->view->cwd);
    a->typed_len = strlen(a->typed);
    a->typed_caret = a->typed_len;
    a->dirty = true;
}

static void typed_changed(App *a) {
    if (a->input_mode == INPUT_SEARCH) {
        search_release(a->search);
        a->search = NULL;
        a->search_first = 0;
    } else if (a->input_mode == INPUT_BATCH) {
        app_batch_preview(a);
    }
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
    typed_changed(a);
}

void app_typed_delete(App *a) {
    if (!a || !a->typing || a->typed_caret >= a->typed_len) {
        return;
    }

    memmove(a->typed + a->typed_caret, a->typed + a->typed_caret + 1,
            a->typed_len - a->typed_caret - 1);
    a->typed_len--;
    a->typed[a->typed_len] = '\0';
    typed_changed(a);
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
    typed_changed(a);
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
    path_join(joined, a->view->cwd, name);
    int rc = platform_open_file(joined);
    if (rc != 0) {
        app_set_status((App *)a, "%s: %s", joined, strerror(errno));
    }
    return rc;
}
