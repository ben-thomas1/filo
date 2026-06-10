#include "fs/ops.h"

#include "fs/path.h"

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int fs_mkdir(const char *path) {
    return mkdir(path, 0777);
}

int fs_touch(const char *path) {
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        return -1;
    }
    return close(fd);
}

int fs_rename(const char *old_path, const char *new_path) {
    return rename(old_path, new_path);
}

int fs_remove_recursive(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) {
        return -1;
    }

    if (!S_ISDIR(st.st_mode)) {
        return unlink(path);
    }

    DIR *d = opendir(path);
    if (!d) {
        return -1;
    }

    struct dirent *e;
    while ((e = readdir(d))) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }

        char child[PATH_MAX];
        path_join(child, path, e->d_name);
        if (fs_remove_recursive(child) != 0) {
            closedir(d);
            return -1;
        }
    }

    closedir(d);
    return rmdir(path);
}
