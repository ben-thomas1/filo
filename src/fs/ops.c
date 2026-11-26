#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "fs/ops.h"

#include "fs/path.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int fs_mkdir(const char *path) {
    return mkdir(path, 0777);
}

int fs_mkdirs(const char *path) {
    char buf[PATH_MAX];
    snprintf(buf, sizeof buf, "%s", path);

    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(buf, 0777) != 0 && errno != EEXIST) {
                return -1;
            }
            *p = '/';
        }
    }
    if (mkdir(buf, 0777) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

int fs_touch(const char *path) {
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        return -1;
    }
    return close(fd);
}

int fs_rename(const char *old_path, const char *new_path) {
#if defined(__APPLE__)
    return renamex_np(old_path, new_path, RENAME_EXCL);
#else
    return renameat2(AT_FDCWD, old_path, AT_FDCWD, new_path, RENAME_NOREPLACE);
#endif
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

static int copy_file(const char *src, const char *dst, mode_t mode, TransferProgress *progress) {
    int in = open(src, O_RDONLY);
    if (in < 0) {
        return -1;
    }
    int out = open(dst, O_WRONLY | O_CREAT | O_EXCL, mode & 0777);
    if (out < 0) {
        close(in);
        return -1;
    }

    char buf[65536];
    ssize_t r;
    int rc = 0;
    while ((r = read(in, buf, sizeof buf)) > 0) {
        if (progress && atomic_load(&progress->cancel)) {
            errno = ECANCELED;
            rc = -1;
            goto done;
        }
        ssize_t off = 0;
        while (off < r) {
            ssize_t w = write(out, buf + off, (size_t)(r - off));
            if (w < 0) {
                rc = -1;
                goto done;
            }
            off += w;
            if (progress) { atomic_fetch_add(&progress->bytes, (unsigned long long)w); }
        }
    }
    if (r < 0) {
        rc = -1;
    }
done:
    int err = errno;
    if (close(out) != 0 && rc == 0) {
        err = errno;
        rc = -1;
    }
    close(in);
    if (rc != 0) {
        unlink(dst);
        errno = err;
    }
    return rc;
}

static int copy_entry(const char *src, const char *dst, bool top, TransferProgress *progress) {
    if (progress) {
        if (atomic_load(&progress->cancel)) { errno = ECANCELED; return -1; }
        pthread_mutex_lock(&progress->lock);
        snprintf(progress->current, sizeof progress->current, "%s", src);
        pthread_mutex_unlock(&progress->lock);
    }
    struct stat st;
    if (lstat(src, &st) != 0) {
        return -1;
    }

    if (S_ISLNK(st.st_mode)) {
        char target[PATH_MAX];
        ssize_t n = readlink(src, target, sizeof target - 1);
        if (n < 0) {
            return -1;
        }
        target[n] = '\0';
        return symlink(target, dst);
    }

    if (S_ISDIR(st.st_mode)) {
        if (top) {
            char parent[PATH_MAX], dest[PATH_MAX];
            if (strlen(dst) >= sizeof dest) {
                errno = ENAMETOOLONG;
                return -1;
            }
            strcpy(dest, dst);
            char *slash = strrchr(dest, '/');
            if (slash) {
                *slash = '\0';
            }
            const char *dir = !slash ? "." : slash == dest ? "/" : dest;
            if (!realpath(dir, parent)) {
                return -1;
            }
            for (;;) {
                struct stat ancestor;
                if (stat(parent, &ancestor) != 0) {
                    return -1;
                }
                if (st.st_dev == ancestor.st_dev && st.st_ino == ancestor.st_ino) {
                    errno = EINVAL;
                    return -1;
                }
                if (strcmp(parent, "/") == 0) {
                    break;
                }
                slash = strrchr(parent, '/');
                slash[slash == parent ? 1 : 0] = '\0';
            }
        }
        DIR *d = opendir(src);
        if (!d) {
            return -1;
        }
        if (mkdir(dst, st.st_mode & 0777) != 0) {
            int err = errno;
            closedir(d);
            errno = err;
            return -1;
        }
        int rc = 0;
        struct dirent *e;
        while (rc == 0) {
            errno = 0;
            e = readdir(d);
            if (!e) {
                rc = errno == 0 ? 0 : -1;
                break;
            }
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
                continue;
            }
            char cs[PATH_MAX];
            char cd[PATH_MAX];
            if (snprintf(cs, sizeof cs, "%s/%s", src, e->d_name) >= PATH_MAX ||
                snprintf(cd, sizeof cd, "%s/%s", dst, e->d_name) >= PATH_MAX) {
                errno = ENAMETOOLONG;
                rc = -1;
                break;
            }
            rc = copy_entry(cs, cd, false, progress);
        }
        int err = errno;
        closedir(d);
        if (rc != 0) {
            (void)fs_remove_recursive(dst);
            errno = err;
        }
        return rc;
    }

    if (S_ISREG(st.st_mode)) {
        return copy_file(src, dst, st.st_mode, progress);
    }

    errno = ENOTSUP;
    return -1;
}

int fs_copy_recursive(const char *src, const char *dst) {
    return copy_entry(src, dst, true, NULL);
}

int fs_move(const char *src, const char *dst) {
    return fs_transfer(src, dst, true, NULL);
}

int fs_transfer(const char *src, const char *dst, bool move, TransferProgress *progress) {
    if (progress && atomic_load(&progress->cancel)) { errno = ECANCELED; return -1; }
    if (!move) { return copy_entry(src, dst, true, progress); }
    if (fs_rename(src, dst) == 0) {
        return 0;
    }
    if (errno != EXDEV) {
        return -1;
    }
    if (copy_entry(src, dst, true, progress) != 0) {
        return -1;
    }
    if (progress && atomic_load(&progress->cancel)) {
        (void)fs_remove_recursive(dst);
        errno = ECANCELED;
        return -1;
    }
    return fs_remove_recursive(src);
}

static bool path_taken(const char *p) {
    struct stat st;
    return lstat(p, &st) == 0;
}

void fs_unique_path(const char *dir, const char *name, char out[PATH_MAX]) {
    char cand[PATH_MAX];
    path_join(cand, dir, name);
    if (!path_taken(cand)) {
        snprintf(out, PATH_MAX, "%s", cand);
        return;
    }

    char stem[256];
    char ext[256];
    const char *dot = strrchr(name, '.');
    if (dot && dot != name) {
        size_t slen = (size_t)(dot - name);
        if (slen >= sizeof stem) {
            slen = sizeof stem - 1;
        }
        memcpy(stem, name, slen);
        stem[slen] = '\0';
        snprintf(ext, sizeof ext, "%s", dot);
    } else {
        snprintf(stem, sizeof stem, "%s", name);
        ext[0] = '\0';
    }

    for (int i = 1; i < 10000; i++) {
        char nn[PATH_MAX];
        if (i == 1) {
            snprintf(nn, sizeof nn, "%s copy%s", stem, ext);
        } else {
            snprintf(nn, sizeof nn, "%s copy %d%s", stem, i, ext);
        }
        path_join(cand, dir, nn);
        if (!path_taken(cand)) {
            snprintf(out, PATH_MAX, "%s", cand);
            return;
        }
    }

    path_join(out, dir, name);
}
