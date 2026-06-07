#ifndef FILO_PLATFORM_H
#define FILO_PLATFORM_H

#include <stdint.h>

[[nodiscard]] int platform_open_file(const char *path);
const char **platform_vk_instance_extensions(uint32_t *n);
const char **platform_vk_device_extensions(uint32_t *n);
uint32_t platform_vk_instance_flags(void);

#endif
