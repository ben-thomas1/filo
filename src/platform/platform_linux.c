#include "platform/platform.h"

#include <errno.h>
#include <spawn.h>
#include <stddef.h>

extern char **environ;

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
