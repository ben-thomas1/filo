#ifndef FILO_FS_PATH_H
#define FILO_FS_PATH_H

#include <limits.h>

void path_join(char out[PATH_MAX], const char *dir, const char *name);
void path_normalize(char out[PATH_MAX], const char *in);
[[nodiscard]] int path_canonical(char out[PATH_MAX], const char *in);
void path_parent(char out[PATH_MAX], const char *in);
const char *path_basename(const char *in);

#endif
