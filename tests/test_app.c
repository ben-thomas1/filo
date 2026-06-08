#include "config.h"
#include "ui/app.h"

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

static bool has_name(const App *a, const char *name) {
    for (size_t i = 0; i < a->n_entries; i++) {
        if (strcmp(a->entries[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

int main(void) {
    char tmpl[] = "/tmp/filo-test-app-XXXXXX";
    char *root = mkdtemp(tmpl);
    assert(root);

    char sub[PATH_MAX];
    snprintf(sub, sizeof sub, "%s/sub", root);
    assert(mkdir(sub, 0700) == 0);

    char visible[PATH_MAX];
    snprintf(visible, sizeof visible, "%s/visible.txt", root);
    make_file(visible);

    char hidden[PATH_MAX];
    snprintf(hidden, sizeof hidden, "%s/.hidden", root);
    make_file(hidden);

    Arena arena = arena_create(PER_DIR_BYTES);
    App a;

    assert(app_init(&a, &arena, root) == 0);
    assert(strcmp(a.cwd, root) == 0);
    assert(strcmp(a.typed, root) == 0);
    assert(a.typed_len == strlen(root));
    assert(a.history_len == 1);
    assert(a.history_pos == 0);
    assert(a.cursor == 0);
    assert(a.dirty);
    assert(has_name(&a, "sub"));
    assert(has_name(&a, "visible.txt"));
    assert(!has_name(&a, ".hidden"));

    app_enter_dir(&a, "sub");
    assert(strcmp(a.cwd, sub) == 0);
    assert(a.history_len == 2);
    assert(a.history_pos == 1);

    app_back(&a);
    assert(strcmp(a.cwd, root) == 0);
    assert(a.history_pos == 0);

    app_forward(&a);
    assert(strcmp(a.cwd, sub) == 0);
    assert(a.history_pos == 1);

    app_go_up(&a);
    assert(strcmp(a.cwd, root) == 0);
    assert(a.history_pos == 2);

    snprintf(a.typed, sizeof a.typed, "sub");
    a.typed_len = strlen(a.typed);
    a.typing = true;
    app_go_typed(&a);
    assert(strcmp(a.cwd, sub) == 0);
    assert(!a.typing);

    app_begin_typed(&a, "/no/such/path");
    app_go_typed(&a);
    assert(strcmp(a.cwd, sub) == 0);
    assert(a.status[0] != '\0');
    app_cancel_typed(&a);
    assert(!a.typing);
    assert(strcmp(a.typed, a.cwd) == 0);

    app_begin_typed(&a, "");
    app_typed_codepoint(&a, 'a');
    app_typed_codepoint(&a, '/');
    app_typed_codepoint(&a, 'b');
    assert(strcmp(a.typed, "a/b") == 0);
    app_typed_backspace(&a);
    assert(strcmp(a.typed, "a/") == 0);

    app_back(&a);
    app_toggle_hidden(&a);
    assert(a.show_hidden);
    assert(has_name(&a, ".hidden"));

    app_set_sort(&a, SORT_SIZE);
    assert(a.sort == SORT_SIZE);

    app_refresh(&a);
    assert(strcmp(a.cwd, root) == 0);
    assert(a.status[0] == '\0');

    arena_destroy(&arena);

    assert(unlink(hidden) == 0);
    assert(unlink(visible) == 0);
    assert(rmdir(sub) == 0);
    assert(rmdir(root) == 0);

    return 0;
}
