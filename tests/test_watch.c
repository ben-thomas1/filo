#include "fs/path.h"
#include "platform/platform.h"

#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <unistd.h>

static void make_file(const char *p) {
    int fd = open(p, O_CREAT | O_WRONLY, 0600);
    assert(fd >= 0);
    assert(close(fd) == 0);
}

int main(void) {
    char tmpl[] = "/tmp/filo-test-watch-XXXXXX";
    assert(mkdtemp(tmpl));

    DirWatch *w = platform_dirwatch_open(tmpl);
    assert(w);

    /* an event created after open() is queued; wait() returns immediately */
    char f[PATH_MAX];
    path_join(f, tmpl, "new.txt");
    make_file(f);
    assert(platform_dirwatch_wait(w) == true);

    /* stop makes the next wait() return false rather than blocking */
    platform_dirwatch_stop(w);
    assert(platform_dirwatch_wait(w) == false);

    platform_dirwatch_close(w);

    assert(unlink(f) == 0);
    assert(rmdir(tmpl) == 0);
    return 0;
}
