#ifndef FILO_FS_INFO_H
#define FILO_FS_INFO_H

#include <limits.h>
#include <stddef.h>
#include <sys/stat.h>

#define INFO_LINE_MAX 256
#define INFO_MAX_LINES 64

typedef enum {
    FI_FILE,
    FI_DIR,
    FI_SYMLINK,
    FI_OTHER,
} FileKind;

typedef struct {
    char path[PATH_MAX];
    FileKind kind;
    struct stat st;
    union {
        struct {
            bool scanned;
            unsigned long long total_bytes;
            unsigned long long file_count;
            unsigned long long dir_count;
        } dir;
        struct {
            char target[PATH_MAX];
            bool has_target;
            struct stat target_st;
        } link;
    } u;
} FileInfo;

[[nodiscard]] int fs_collect_info(const char *path, FileInfo *out);
size_t fs_format_info(const FileInfo *fi, char out[][INFO_LINE_MAX], size_t max);

#endif
