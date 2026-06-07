#include "fs/path.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static void expect_norm(const char *in, const char *want) {
    char out[PATH_MAX];
    path_normalize(out, in);
    if (strcmp(out, want) != 0) {
        fprintf(stderr, "path_normalize(%s): got %s, want %s\n", in, out, want);
        assert(strcmp(out, want) == 0);
    }
}

int main(void) {
    char out[PATH_MAX];

    path_join(out, "/tmp", "file");
    assert(strcmp(out, "/tmp/file") == 0);

    path_join(out, "/tmp/", "file");
    assert(strcmp(out, "/tmp/file") == 0);

    expect_norm("/", "/");
    expect_norm("/a/./b/../c", "/a/c");
    expect_norm("/a//b///c", "/a/b/c");
    expect_norm("/a/b/../..", "/");
    expect_norm("a/./b/../c", "a/c");
    expect_norm("a/../../b", "../b");

    path_parent(out, "/a/b/c");
    assert(strcmp(out, "/a/b") == 0);

    path_parent(out, "/");
    assert(strcmp(out, "/") == 0);

    path_parent(out, "a/b");
    assert(strcmp(out, "a") == 0);

    assert(strcmp(path_basename("/a/b/c"), "c") == 0);
    assert(strcmp(path_basename("/"), "/") == 0);

    assert(path_canonical(out, ".") == 0);

    return 0;
}
