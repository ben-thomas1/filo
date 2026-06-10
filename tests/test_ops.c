#include "fs/ops.h"
#include "fs/path.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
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

static bool is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool exists(const char *path) {
    struct stat st;
    return lstat(path, &st) == 0;
}

int main(void) {
    char tmpl[] = "/tmp/filo-test-ops-XXXXXX";
    assert(mkdtemp(tmpl));

    char root[PATH_MAX];
    assert(realpath(tmpl, root));

    /* fs_mkdir creates a directory */
    char a_dir[PATH_MAX];
    path_join(a_dir, root, "a");
    assert(fs_mkdir(a_dir) == 0);
    assert(is_dir(a_dir));

    /* fs_rename moves it */
    char b_dir[PATH_MAX];
    path_join(b_dir, root, "b");
    assert(fs_rename(a_dir, b_dir) == 0);
    assert(!exists(a_dir));
    assert(is_dir(b_dir));

    /* fs_remove_recursive removes a populated tree */
    char file[PATH_MAX];
    path_join(file, b_dir, "f.txt");
    make_file(file);

    char sub[PATH_MAX];
    path_join(sub, b_dir, "sub");
    assert(fs_mkdir(sub) == 0);

    char subfile[PATH_MAX];
    path_join(subfile, sub, "g.txt");
    make_file(subfile);

    assert(fs_remove_recursive(b_dir) == 0);
    assert(!exists(b_dir));

    /* fs_touch creates an empty file; fails if it exists */
    char touched[PATH_MAX];
    path_join(touched, root, "t.txt");
    assert(fs_touch(touched) == 0);
    assert(exists(touched));
    assert(!is_dir(touched));
    assert(fs_touch(touched) == -1);

    /* fs_remove_recursive on a single file */
    char lone[PATH_MAX];
    path_join(lone, root, "lone.txt");
    make_file(lone);
    assert(fs_remove_recursive(lone) == 0);
    assert(!exists(lone));

    assert(fs_remove_recursive(touched) == 0);

    /* error path: missing target sets errno */
    char missing[PATH_MAX];
    path_join(missing, root, "nope");
    errno = 0;
    assert(fs_remove_recursive(missing) == -1);
    assert(errno == ENOENT);

    assert(rmdir(root) == 0);
    return 0;
}
