#include "config.h"
#include "ui/listview.h"

#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void make_file(const char *path) {
    int fd = open(path, O_CREAT | O_WRONLY, 0600);
    assert(fd >= 0);
    assert(write(fd, "x", 1) == 1);
    assert(close(fd) == 0);
}

static size_t index_of(const App *a, const char *name) {
    for (size_t i = 0; i < a->view->n_entries; i++) {
        if (strcmp(view_entry(a->view, i)->name, name) == 0) {
            return i;
        }
    }
    assert(false);
}

static size_t selected_count(const App *a) {
    size_t n = 0;
    for (size_t i = 0; i < a->view->n_entries; i++) {
        n += view_entry(a->view, i)->selected ? 1u : 0u;
    }
    return n;
}

int main(void) {
    char tmpl[] = "/tmp/filo-test-listview-XXXXXX";
    assert(mkdtemp(tmpl));

    char root[PATH_MAX];
    assert(realpath(tmpl, root));

    char sub[PATH_MAX];
    snprintf(sub, sizeof sub, "%s/sub", root);
    assert(mkdir(sub, 0700) == 0);

    char a_file[PATH_MAX];
    snprintf(a_file, sizeof a_file, "%s/a.txt", root);
    make_file(a_file);

    char b_file[PATH_MAX];
    snprintf(b_file, sizeof b_file, "%s/b.txt", root);
    make_file(b_file);

    char c_file[PATH_MAX];
    snprintf(c_file, sizeof c_file, "%s/c.txt", root);
    make_file(c_file);

    Arena arena = arena_create(PER_DIR_BYTES);
    App a;
    assert(app_init(&a, &arena, root) == 0);

    listview_set_layout((ListLayout){
        .row_h = 10.0f,
        .x_name = 0.0f,
        .x_size = 100.0f,
        .x_date = 200.0f,
        .top = 5.0f,
        .viewport_w = 300.0f,
        .viewport_h = 30.0f,
    });

    assert(listview_button_hit(&a, 50.0, 30.0) == LIST_BUTTON_NONE);
    assert(listview_button_hit(&a, 240.0, 30.0) == LIST_BUTTON_UP);
    assert(listview_button_hit(&a, 300.0, 30.0) == LIST_BUTTON_HOME);
    assert(listview_button_hit(&a, 400.0, 30.0) == LIST_BUTTON_REFRESH);
    assert(listview_button_hit(&a, 560.0, 30.0) == LIST_BUTTON_HIDDEN);
    assert(listview_button_hit(&a, 560.0, 60.0) == LIST_BUTTON_NONE);

    assert(listview_path_hit(&a, 100.0, 70.0));
    assert(!listview_path_hit(&a, 100.0, 40.0));
    assert(!listview_path_hit(&a, 100.0, 110.0));
    assert(!listview_path_hit(&a, 295.0, 70.0));

    assert(listview_hit(&a, 1.0, 4.0) == -1);
    assert(listview_hit(&a, 1.0, 5.0) == 0);
    assert(listview_hit(&a, 1.0, 14.9) == 0);
    assert(listview_hit(&a, 1.0, 15.0) == 1);
    assert(listview_hit(&a, 1.0, 35.0) == -1);

    listview_click(&a, 1.0, 15.0, false, false);
    assert(a.view->cursor == 1);
    assert(view_entry(a.view, 1)->selected);
    assert(selected_count(&a) == 1);

    listview_click(&a, 1.0, 25.0, true, false);
    assert(a.view->cursor == 2);
    assert(selected_count(&a) == 2);

    listview_click(&a, 1.0, 15.0, false, true);
    assert(!view_entry(a.view, 1)->selected);
    assert(selected_count(&a) == 1);

    listview_scroll(&a, -100.0);
    assert(a.view->scroll_px == 10);
    assert(listview_hit(&a, 1.0, 5.0) == 1);

    listview_move_cursor(&a, -100);
    assert(a.view->cursor == 0);
    assert(a.view->scroll_px == 0);

    listview_move_cursor(&a, 100);
    assert(a.view->cursor == (int)a.view->n_entries - 1);
    assert(a.view->scroll_px == 10);

    Vertex verts[18] = {};
    Batch b = { .out = verts, .cap = 18, .white_u = 0.5f, .white_v = 0.5f };
    r2d_begin(&b, 0);
    listview_emit(&b, &a);
    assert(r2d_end(&b) > 0);

    size_t sub_i = index_of(&a, "sub");
    listview_activate(&a, sub_i);
    assert(strcmp(a.view->cwd, sub) == 0);

    ListLayout layout = listview_layout();
    layout.viewport_w = 640;
    layout.top = 148;
    listview_set_layout(layout);
    DirectoryView *first = a.view;
    app_new_tab(&a);
    app_new_tab(&a);
    DirectoryView *third = a.view;
    app_toggle_split(&a);
    assert(a.other == first);
    assert(listview_tab_click(&a, 350, 127));  // background tab
    assert(a.n_tabs == 2 && a.view == third && a.other == first);
    assert(listview_tab_click(&a, 10, 127));   // label switches focus
    assert(a.view == first && a.other == third);
    assert(listview_tab_click(&a, 350, 127));  // close the other pane
    assert(a.n_tabs == 1 && a.view == first && a.other == NULL);
    assert(listview_tab_click(&a, 170, 127));  // last tab stays open
    assert(a.n_tabs == 1 && a.view == first);
    app_new_tab(&a);
    assert(listview_tab_click(&a, 350, 127));  // active tab
    assert(a.n_tabs == 1 && a.view == first);
    app_free_tabs(&a);
    arena_destroy(&arena);

    assert(unlink(a_file) == 0);
    assert(unlink(b_file) == 0);
    assert(unlink(c_file) == 0);
    assert(rmdir(sub) == 0);
    assert(rmdir(root) == 0);

    return 0;
}
