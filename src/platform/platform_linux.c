#define _GNU_SOURCE
#include "platform/platform.h"

#include <errno.h>
#include <poll.h>
#include <spawn.h>
#include <stddef.h>
#include <stdlib.h>
#include <sys/inotify.h>
#include <unistd.h>

extern char **environ;

int platform_open_terminal(const char *directory) {
    posix_spawn_file_actions_t actions;
    int rc = posix_spawn_file_actions_init(&actions);
    if (rc) { errno = rc; return -1; }
    rc = posix_spawn_file_actions_addchdir_np(&actions, directory);
    if (!rc) {
        const char *programs[] = { getenv("TERMINAL"), "x-terminal-emulator", "gnome-terminal", "konsole", "xterm" };
        rc = ENOENT;
        for (size_t i = 0; i < sizeof programs / sizeof programs[0] && rc == ENOENT; i++) {
            if (!programs[i] || !programs[i][0]) { continue; }
            char *argv[] = { (char *)programs[i], NULL };
            pid_t pid;
            rc = posix_spawnp(&pid, argv[0], &actions, NULL, argv, environ);
        }
    }
    posix_spawn_file_actions_destroy(&actions);
    if (rc) { errno = rc; return -1; }
    return 0;
}

int platform_open_file(const char *path) {
    char *argv[] = { "xdg-open", (char *)path, NULL };
    pid_t pid;
    int rc = posix_spawnp(&pid, "xdg-open", NULL, NULL, argv, environ);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    return 0;
}

const char **platform_vk_instance_extensions(uint32_t *n) {
    *n = 0;
    return NULL;
}

const char **platform_vk_device_extensions(uint32_t *n) {
    *n = 0;
    return NULL;
}

uint32_t platform_vk_instance_flags(void) {
    return 0;
}

struct DirWatch {
    int ifd;
    int wd;
    int stop_r;
    int stop_w;
};

DirWatch *platform_dirwatch_open(const char *path) {
    int ifd = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (ifd < 0) {
        return NULL;
    }
    int wd = inotify_add_watch(ifd, path,
                               IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO |
                                   IN_MOVE_SELF | IN_DELETE_SELF | IN_MODIFY);
    if (wd < 0) {
        close(ifd);
        return NULL;
    }
    int sp[2];
    if (pipe(sp) != 0) {
        close(ifd);
        return NULL;
    }

    DirWatch *w = malloc(sizeof *w);
    if (!w) {
        close(ifd);
        close(sp[0]);
        close(sp[1]);
        return NULL;
    }
    w->ifd = ifd;
    w->wd = wd;
    w->stop_r = sp[0];
    w->stop_w = sp[1];
    return w;
}

bool platform_dirwatch_wait(DirWatch *w) {
    struct pollfd fds[2] = {
        { .fd = w->ifd, .events = POLLIN },
        { .fd = w->stop_r, .events = POLLIN },
    };
    if (poll(fds, 2, -1) <= 0) {
        return false;
    }
    if (fds[1].revents & POLLIN) {
        return false;  // stop signaled
    }
    if (fds[0].revents & POLLIN) {
        char buf[4096];
        return read(w->ifd, buf, sizeof buf) > 0;
    }
    return false;
}

void platform_dirwatch_stop(DirWatch *w) {
    char b = 'x';
    (void)write(w->stop_w, &b, 1);
}

void platform_dirwatch_close(DirWatch *w) {
    if (!w) {
        return;
    }
    close(w->ifd);
    close(w->stop_r);
    close(w->stop_w);
    free(w);
}
