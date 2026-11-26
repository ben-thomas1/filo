#include "platform/platform.h"

#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stddef.h>
#include <stdlib.h>
#include <sys/event.h>
#include <unistd.h>

#define VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR 0x00000001u

extern char **environ;

static const char *INST_EXTS[] = { "VK_KHR_portability_enumeration" };
static const char *DEV_EXTS[] = { "VK_KHR_portability_subset" };

int platform_open_terminal(const char *directory) {
    char *argv[] = { "open", "-a", "Terminal", (char *)directory, NULL };
    pid_t pid;
    int rc = posix_spawn(&pid, "/usr/bin/open", NULL, NULL, argv, environ);
    if (rc) { errno = rc; return -1; }
    return 0;
}

int platform_open_file(const char *path) {
    char *argv[] = { "open", (char *)path, NULL };
    pid_t pid;
    int rc = posix_spawnp(&pid, "open", NULL, NULL, argv, environ);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    return 0;
}

const char **platform_vk_instance_extensions(uint32_t *n) {
    *n = 1;
    return INST_EXTS;
}

const char **platform_vk_device_extensions(uint32_t *n) {
    *n = 1;
    return DEV_EXTS;
}

uint32_t platform_vk_instance_flags(void) {
    return VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
}

struct DirWatch {
    int kq;
    int fd;
    int stop_r;
    int stop_w;
};

DirWatch *platform_dirwatch_open(const char *path) {
    int fd = open(path, O_EVTONLY);
    if (fd < 0) {
        return NULL;
    }
    int kq = kqueue();
    if (kq < 0) {
        close(fd);
        return NULL;
    }
    int sp[2];
    if (pipe(sp) != 0) {
        close(fd);
        close(kq);
        return NULL;
    }

    struct kevent ev[2];
    EV_SET(&ev[0], (uintptr_t)fd, EVFILT_VNODE, EV_ADD | EV_CLEAR,
           NOTE_WRITE | NOTE_DELETE | NOTE_RENAME, 0, NULL);
    EV_SET(&ev[1], (uintptr_t)sp[0], EVFILT_READ, EV_ADD, 0, 0, NULL);
    if (kevent(kq, ev, 2, NULL, 0, NULL) < 0) {
        close(fd);
        close(kq);
        close(sp[0]);
        close(sp[1]);
        return NULL;
    }

    DirWatch *w = malloc(sizeof *w);
    if (!w) {
        close(fd);
        close(kq);
        close(sp[0]);
        close(sp[1]);
        return NULL;
    }
    w->kq = kq;
    w->fd = fd;
    w->stop_r = sp[0];
    w->stop_w = sp[1];
    return w;
}

bool platform_dirwatch_wait(DirWatch *w) {
    struct kevent ev;
    int n = kevent(w->kq, NULL, 0, &ev, 1, NULL);
    if (n <= 0) {
        return false;
    }
    return ev.filter != EVFILT_READ;  // EVFILT_READ == stop pipe
}

void platform_dirwatch_stop(DirWatch *w) {
    char b = 'x';
    (void)write(w->stop_w, &b, 1);
}

void platform_dirwatch_close(DirWatch *w) {
    if (!w) {
        return;
    }
    close(w->kq);
    close(w->fd);
    close(w->stop_r);
    close(w->stop_w);
    free(w);
}
