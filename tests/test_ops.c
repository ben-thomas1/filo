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
    char conflict[PATH_MAX];
    path_join(conflict, root, "conflict");
    make_file(conflict);
    assert(fs_rename(conflict, touched) == -1 && errno == EEXIST);
    assert(exists(conflict));
    assert(unlink(conflict) == 0);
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

    /* fs_copy_recursive: tree copied, source intact */
    char ctree[PATH_MAX];
    char cfile[PATH_MAX];
    char csub[PATH_MAX];
    char csubf[PATH_MAX];
    path_join(ctree, root, "ctree");
    assert(fs_mkdir(ctree) == 0);
    path_join(cfile, ctree, "f.txt");
    make_file(cfile);
    path_join(csub, ctree, "s");
    assert(fs_mkdir(csub) == 0);
    path_join(csubf, csub, "g.txt");
    make_file(csubf);

    char cdst[PATH_MAX];
    path_join(cdst, root, "ctree-copy");
    assert(fs_copy_recursive(ctree, cdst) == 0);
    char check[PATH_MAX];
    path_join(check, cdst, "f.txt");
    assert(exists(check));
    path_join(check, cdst, "s/g.txt");
    assert(exists(check));
    assert(exists(cfile)); /* source still present */

    char alias[PATH_MAX];
    path_join(alias, root, "alias");
    assert(symlink(csub, alias) == 0);
    path_join(check, alias, "nested-copy");
    assert(fs_copy_recursive(ctree, check) == -1 && errno == EINVAL);
    assert(!exists(check));
    assert(unlink(alias) == 0);

    char fifo[PATH_MAX];
    path_join(fifo, ctree, "pipe");
    assert(mkfifo(fifo, 0600) == 0);
    path_join(check, root, "unsupported");
    assert(fs_copy_recursive(ctree, check) == -1 && errno == ENOTSUP);
    assert(exists(fifo));
    assert(!exists(check));

    TransferProgress progress = { .lock = PTHREAD_MUTEX_INITIALIZER };
    atomic_store(&progress.cancel, true);
    assert(fs_transfer(cfile, check, true, &progress) == -1 && errno == ECANCELED);
    assert(exists(cfile) && !exists(check));
    atomic_store(&progress.cancel, false);
    assert(fs_transfer(cfile, check, false, &progress) == 0);
    assert(atomic_load(&progress.bytes) == 1);
    pthread_mutex_destroy(&progress.lock);
    assert(unlink(check) == 0);

    /* fs_move within a dir: source gone, dest present */
    char msrc[PATH_MAX];
    char mdst[PATH_MAX];
    path_join(msrc, root, "mv-src.txt");
    make_file(msrc);
    path_join(mdst, root, "mv-dst.txt");
    assert(fs_move(msrc, mdst) == 0);
    assert(!exists(msrc));
    assert(exists(mdst));

    /* fs_unique_path: name -> name copy -> name copy 2, with extension */
    char u1[PATH_MAX];
    char u2[PATH_MAX];
    char u3[PATH_MAX];
    char base[PATH_MAX];
    path_join(base, root, "u.txt");
    make_file(base);
    fs_unique_path(root, "u.txt", u1);
    assert(strcmp(u1 + strlen(root), "/u copy.txt") == 0);
    make_file(u1);
    fs_unique_path(root, "u.txt", u2);
    assert(strcmp(u2 + strlen(root), "/u copy 2.txt") == 0);
    fs_unique_path(root, "absent.txt", u3);
    assert(strcmp(u3 + strlen(root), "/absent.txt") == 0);

    assert(fs_remove_recursive(ctree) == 0);
    assert(fs_remove_recursive(cdst) == 0);
    assert(unlink(mdst) == 0);
    assert(unlink(base) == 0);
    assert(unlink(u1) == 0);

    /* fs_mkdirs creates nested paths and is idempotent */
    char nested[PATH_MAX];
    path_join(nested, root, "x/y/z");
    assert(fs_mkdirs(nested) == 0);
    assert(is_dir(nested));
    assert(fs_mkdirs(nested) == 0);
    assert(fs_remove_recursive(nested) == 0);
    char xdir[PATH_MAX];
    path_join(xdir, root, "x");
    assert(fs_remove_recursive(xdir) == 0);

    assert(rmdir(root) == 0);
    return 0;
}
