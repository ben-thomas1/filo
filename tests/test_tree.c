#include "config.h"
#include "fs/path.h"
#include "ui/tree.h"

#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void make_file(const char *p) {
    int fd = open(p, O_CREAT | O_WRONLY, 0600);
    assert(fd >= 0);
    assert(close(fd) == 0);
}

int main(void) {
    char tmpl[] = "/tmp/filo-test-tree-XXXXXX";
    assert(mkdtemp(tmpl));

    char root[PATH_MAX];
    assert(realpath(tmpl, root));

    char a[PATH_MAX];
    char bdir[PATH_MAX];
    char hidden[PATH_MAX];
    char file[PATH_MAX];
    char asub[PATH_MAX];
    path_join(a, root, "a");
    assert(mkdir(a, 0700) == 0);
    path_join(bdir, root, "b");
    assert(mkdir(bdir, 0700) == 0);
    path_join(hidden, root, ".hidden");
    assert(mkdir(hidden, 0700) == 0);
    path_join(file, root, "f.txt");
    make_file(file);
    path_join(asub, a, "sub");
    assert(mkdir(asub, 0700) == 0);

    /* directories only, hidden excluded, sorted */
    Tree t;
    tree_init(&t, root);
    assert(t.root && !t.root->expanded);
    assert(tree_visible_count(&t) == 1);

    tree_toggle(&t, t.root, false);
    assert(t.root->expanded && t.root->loaded);
    assert(t.root->n_children == 2);
    assert(strcmp(t.root->children[0].name, "a") == 0);
    assert(strcmp(t.root->children[1].name, "b") == 0);
    assert(tree_visible_count(&t) == 3);

    /* expand a nested directory */
    tree_toggle(&t, &t.root->children[0], false);
    assert(t.root->children[0].n_children == 1);
    assert(strcmp(t.root->children[0].children[0].name, "sub") == 0);
    assert(tree_visible_count(&t) == 4);

    /* collapse retains children but hides them */
    tree_toggle(&t, t.root, false);
    assert(!t.root->expanded);
    assert(tree_visible_count(&t) == 1);

    tree_free(&t);

    /* show_hidden includes dotfiles */
    Tree t2;
    tree_init(&t2, root);
    tree_toggle(&t2, t2.root, true);
    assert(t2.root->n_children == 3);
    assert(strcmp(t2.root->children[0].name, ".hidden") == 0);
    tree_free(&t2);

    /* tree_target_path maps row y -> node path (default layout: top=0, ROW_H=26) */
    Tree t3;
    tree_init(&t3, root);
    tree_toggle(&t3, t3.root, false);
    char tp[PATH_MAX];
    assert(tree_target_path(&t3, 5.0, 5.0, tp) && strcmp(tp, root) == 0);
    assert(tree_target_path(&t3, 5.0, 31.0, tp) && strcmp(tp, a) == 0);
    assert(tree_target_path(&t3, 5.0, 57.0, tp) && strcmp(tp, bdir) == 0);
    assert(!tree_target_path(&t3, 5.0, 5000.0, tp));

    /* tree_refresh keeps expansion and picks up newly-created dirs */
    tree_toggle(&t3, &t3.root->children[0], false);  /* expand "a" */
    char anew[PATH_MAX];
    path_join(anew, a, "newdir");
    assert(mkdir(anew, 0700) == 0);
    tree_refresh(&t3, false);
    assert(t3.root->expanded);
    assert(t3.root->children[0].expanded);
    assert(t3.root->children[0].n_children == 2);
    tree_free(&t3);
    assert(rmdir(anew) == 0);

    /* tree_scroll_x clamps to [0, content_w - TREE_W] */
    Tree t4;
    tree_init(&t4, root);
    t4.content_w = 1000.0f;
    tree_scroll_x(&t4, -100.0);
    assert(t4.scroll_x == 100.0f);
    tree_scroll_x(&t4, -100000.0);
    assert(t4.scroll_x == 1000.0f - (float)TREE_W);
    tree_scroll_x(&t4, 100000.0);
    assert(t4.scroll_x == 0.0f);
    tree_free(&t4);

    assert(rmdir(asub) == 0);
    assert(rmdir(a) == 0);
    assert(rmdir(bdir) == 0);
    assert(rmdir(hidden) == 0);
    assert(unlink(file) == 0);
    assert(rmdir(root) == 0);
    return 0;
}
