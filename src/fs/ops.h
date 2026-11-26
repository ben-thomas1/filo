#ifndef FILO_FS_OPS_H
#define FILO_FS_OPS_H

#include <limits.h>
#include <stdatomic.h>
#include <pthread.h>

typedef struct {
    atomic_bool cancel;
    atomic_ullong bytes;
    pthread_mutex_t lock;
    char current[PATH_MAX];
} TransferProgress;

[[nodiscard]] int fs_transfer(const char *src, const char *dst, bool move, TransferProgress *progress);

[[nodiscard]] int fs_mkdir(const char *path);
[[nodiscard]] int fs_mkdirs(const char *path);
[[nodiscard]] int fs_touch(const char *path);
[[nodiscard]] int fs_rename(const char *old_path, const char *new_path);
[[nodiscard]] int fs_remove_recursive(const char *path);
[[nodiscard]] int fs_copy_recursive(const char *src, const char *dst);
[[nodiscard]] int fs_move(const char *src, const char *dst);
void fs_unique_path(const char *dir, const char *name, char out[PATH_MAX]);

#endif
