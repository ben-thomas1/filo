#include "platform/platform.h"

#include <errno.h>
#include <spawn.h>
#include <stddef.h>

#define VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR 0x00000001u

extern char **environ;

static const char *INST_EXTS[] = { "VK_KHR_portability_enumeration" };
static const char *DEV_EXTS[] = { "VK_KHR_portability_subset" };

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
