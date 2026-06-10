#include "fs/info.h"
#include "fs/path.h"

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
    assert(write(fd, "x", 1) == 1);
    assert(close(fd) == 0);
}

int main(void) {
    char tmpl[] = "/tmp/filo-test-info-XXXXXX";
    assert(mkdtemp(tmpl));

    char root[PATH_MAX];
    assert(realpath(tmpl, root));

    char a[PATH_MAX];
    char bf[PATH_MAX];
    char sub[PATH_MAX];
    char c[PATH_MAX];
    path_join(a, root, "a.txt");
    make_file(a);
    path_join(bf, root, "b.txt");
    make_file(bf);
    path_join(sub, root, "sub");
    assert(mkdir(sub, 0700) == 0);
    path_join(c, sub, "c.txt");
    make_file(c);

    /* directory: collected fast, totals filled asynchronously elsewhere */
    FileInfo fi;
    assert(fs_collect_info(root, &fi) == 0);
    assert(fi.kind == FI_DIR);
    assert(!fi.u.dir.scanned);
    assert(fi.u.dir.file_count == 0);

    /* regular file */
    assert(fs_collect_info(a, &fi) == 0);
    assert(fi.kind == FI_FILE);
    assert(fi.st.st_size == 1);

    /* symlink: link + resolved target */
    char link[PATH_MAX];
    path_join(link, root, "link");
    assert(symlink("a.txt", link) == 0);
    assert(fs_collect_info(link, &fi) == 0);
    assert(fi.kind == FI_SYMLINK);
    assert(strcmp(fi.u.link.target, "a.txt") == 0);
    assert(fi.u.link.has_target);
    assert(fi.u.link.target_st.st_size == 1);

    /* formatting */
    char lines[INFO_MAX_LINES][INFO_LINE_MAX];
    size_t n = fs_format_info(&fi, lines, INFO_MAX_LINES);
    assert(n > 0 && n <= INFO_MAX_LINES);
    assert(strncmp(lines[0], "Name:", 5) == 0);

    /* missing target errors */
    char missing[PATH_MAX];
    path_join(missing, root, "nope");
    assert(fs_collect_info(missing, &fi) == -1);

    assert(unlink(link) == 0);
    assert(unlink(c) == 0);
    assert(rmdir(sub) == 0);
    assert(unlink(bf) == 0);
    assert(unlink(a) == 0);
    assert(rmdir(root) == 0);
    return 0;
}
