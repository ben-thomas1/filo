#ifndef FILO_FS_OPS_H
#define FILO_FS_OPS_H

[[nodiscard]] int fs_mkdir(const char *path);
[[nodiscard]] int fs_touch(const char *path);
[[nodiscard]] int fs_rename(const char *old_path, const char *new_path);
[[nodiscard]] int fs_remove_recursive(const char *path);

#endif
