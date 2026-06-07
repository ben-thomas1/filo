#include "config.h"
#include "fs/dir.h"
#include "memory.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static bool has_entry(const Entry *entries, size_t n, const char *name, EntryType type) {
    for (size_t i = 0; i < n; i++) {
        if (strcmp(entries[i].name, name) == 0 && entries[i].type == type) {
            return true;
        }
    }
    return false;
}

int main(void) {
    char tmpl[] = "/tmp/filo-test-dir-XXXXXX";
    char *dir = mkdtemp(tmpl);
    assert(dir);

    char file_path[PATH_MAX];
    snprintf(file_path, sizeof file_path, "%s/b.txt", dir);
    int fd = open(file_path, O_CREAT | O_WRONLY, 0600);
    assert(fd >= 0);
    assert(write(fd, "hello", 5) == 5);
    assert(close(fd) == 0);

    char subdir_path[PATH_MAX];
    snprintf(subdir_path, sizeof subdir_path, "%s/a-dir", dir);
    assert(mkdir(subdir_path, 0700) == 0);

    char hidden_path[PATH_MAX];
    snprintf(hidden_path, sizeof hidden_path, "%s/.hidden", dir);
    fd = open(hidden_path, O_CREAT | O_WRONLY, 0600);
    assert(fd >= 0);
    assert(close(fd) == 0);

    Arena arena = arena_create(PER_DIR_BYTES);
    Entry *entries = NULL;
    size_t n = 0;

    assert(list_dir(&arena, dir, SORT_NAME, false, &entries, &n) == 0);
    assert(n == 2);
    assert(entries[0].type == ENTRY_DIR);
    assert(strcmp(entries[0].name, "a-dir") == 0);
    assert(has_entry(entries, n, "b.txt", ENTRY_FILE));
    assert(!has_entry(entries, n, ".hidden", ENTRY_FILE));

    assert(list_dir(&arena, dir, SORT_NAME, true, &entries, &n) == 0);
    assert(n == 3);
    assert(has_entry(entries, n, ".hidden", ENTRY_FILE));

    assert(list_dir(&arena, "/tmp/filo-no-such-dir", SORT_NAME, false, &entries, &n) == -1);
    assert(errno == ENOENT);

    arena_destroy(&arena);

    assert(unlink(hidden_path) == 0);
    assert(unlink(file_path) == 0);
    assert(rmdir(subdir_path) == 0);
    assert(rmdir(dir) == 0);

    return 0;
}
