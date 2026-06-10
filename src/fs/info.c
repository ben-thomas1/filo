#include "fs/info.h"

#include "fs/path.h"

#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/sysmacros.h>
#endif

int fs_collect_info(const char *path, FileInfo *out) {
    memset(out, 0, sizeof *out);
    snprintf(out->path, sizeof out->path, "%s", path);

    if (lstat(path, &out->st) != 0) {
        return -1;
    }

    if (S_ISLNK(out->st.st_mode)) {
        out->kind = FI_SYMLINK;
        ssize_t n = readlink(path, out->u.link.target, sizeof out->u.link.target - 1);
        out->u.link.target[n >= 0 ? n : 0] = '\0';
        if (stat(path, &out->u.link.target_st) == 0) {
            out->u.link.has_target = true;
        }
    } else if (S_ISDIR(out->st.st_mode)) {
        out->kind = FI_DIR;  // totals filled asynchronously; scanned stays false
    } else if (S_ISREG(out->st.st_mode)) {
        out->kind = FI_FILE;
    } else {
        out->kind = FI_OTHER;
    }

    return 0;
}

static void human(unsigned long long b, char out[32]) {
    static const char *unit[] = { "B", "KiB", "MiB", "GiB", "TiB" };
    double v = (double)b;
    int i = 0;
    while (v >= 1024.0 && i < 4) {
        v /= 1024.0;
        i++;
    }
    if (i == 0) {
        snprintf(out, 32, "%llu B", b);
    } else {
        snprintf(out, 32, "%.1f %s", v, unit[i]);
    }
}

static void perms(mode_t m, char out[11]) {
    out[0] = S_ISDIR(m) ? 'd' : S_ISLNK(m) ? 'l' : S_ISCHR(m) ? 'c'
             : S_ISBLK(m) ? 'b' : S_ISFIFO(m) ? 'p' : S_ISSOCK(m) ? 's' : '-';
    out[1] = (m & S_IRUSR) ? 'r' : '-';
    out[2] = (m & S_IWUSR) ? 'w' : '-';
    out[3] = (m & S_IXUSR) ? 'x' : '-';
    out[4] = (m & S_IRGRP) ? 'r' : '-';
    out[5] = (m & S_IWGRP) ? 'w' : '-';
    out[6] = (m & S_IXGRP) ? 'x' : '-';
    out[7] = (m & S_IROTH) ? 'r' : '-';
    out[8] = (m & S_IWOTH) ? 'w' : '-';
    out[9] = (m & S_IXOTH) ? 'x' : '-';
    out[10] = '\0';
}

static const char *type_name(mode_t m) {
    if (S_ISREG(m)) {
        return "Regular file";
    }
    if (S_ISDIR(m)) {
        return "Directory";
    }
    if (S_ISLNK(m)) {
        return "Symbolic link";
    }
    if (S_ISCHR(m)) {
        return "Character device";
    }
    if (S_ISBLK(m)) {
        return "Block device";
    }
    if (S_ISFIFO(m)) {
        return "FIFO / pipe";
    }
    if (S_ISSOCK(m)) {
        return "Socket";
    }
    return "Unknown";
}

static void timestr(time_t t, char out[32]) {
    struct tm tm;
    if (localtime_r(&t, &tm)) {
        strftime(out, 32, "%Y-%m-%d %H:%M:%S", &tm);
    } else {
        snprintf(out, 32, "-");
    }
}

size_t fs_format_info(const FileInfo *fi, char out[][INFO_LINE_MAX], size_t max) {
    size_t n = 0;
#define ADD(...)                                            \
    do {                                                    \
        if (n < max) {                                      \
            snprintf(out[n++], INFO_LINE_MAX, __VA_ARGS__); \
        }                                                   \
    } while (0)

    char buf[32];

    ADD("Name: %s", path_basename(fi->path));
    ADD("Path: %s", fi->path);
    ADD("Type: %s", type_name(fi->st.st_mode));

    char perm[11];
    perms(fi->st.st_mode, perm);
    ADD("Permissions: %s (%04o)", perm, (unsigned)(fi->st.st_mode & 07777));

    struct passwd *pw = getpwuid(fi->st.st_uid);
    if (pw) {
        ADD("Owner: %s (%u)", pw->pw_name, (unsigned)fi->st.st_uid);
    } else {
        ADD("Owner: %u", (unsigned)fi->st.st_uid);
    }
    struct group *gr = getgrgid(fi->st.st_gid);
    if (gr) {
        ADD("Group: %s (%u)", gr->gr_name, (unsigned)fi->st.st_gid);
    } else {
        ADD("Group: %u", (unsigned)fi->st.st_gid);
    }

    human((unsigned long long)fi->st.st_size, buf);
    ADD("Size: %lld bytes (%s)", (long long)fi->st.st_size, buf);
    human((unsigned long long)fi->st.st_blocks * 512ull, buf);
    ADD("On disk: %lld bytes (%s)", (long long)fi->st.st_blocks * 512, buf);

    ADD("Links: %lu", (unsigned long)fi->st.st_nlink);
    ADD("Inode: %llu", (unsigned long long)fi->st.st_ino);
    ADD("Device: %u,%u", major(fi->st.st_dev), minor(fi->st.st_dev));
    ADD("Block size: %ld", (long)fi->st.st_blksize);

    timestr(fi->st.st_atime, buf);
    ADD("Accessed: %s", buf);
    timestr(fi->st.st_mtime, buf);
    ADD("Modified: %s", buf);
    timestr(fi->st.st_ctime, buf);
    ADD("Changed:  %s", buf);
#if defined(__APPLE__)
    timestr(fi->st.st_birthtimespec.tv_sec, buf);
    ADD("Created:  %s", buf);
#endif

    switch (fi->kind) {
    case FI_DIR: {
        const char *tail = fi->u.dir.scanned ? "" : " (scanning...)";
        ADD("Contains: %llu files, %llu subdirs%s", fi->u.dir.file_count,
            fi->u.dir.dir_count, tail);
        human(fi->u.dir.total_bytes, buf);
        ADD("Total size: %llu bytes (%s)%s", fi->u.dir.total_bytes, buf, tail);
        break;
    }
    case FI_SYMLINK:
        ADD("Symlink target: %s", fi->u.link.target);
        if (fi->u.link.has_target) {
            ADD("Target type: %s", type_name(fi->u.link.target_st.st_mode));
            human((unsigned long long)fi->u.link.target_st.st_size, buf);
            ADD("Target size: %lld bytes (%s)",
                (long long)fi->u.link.target_st.st_size, buf);
        } else {
            ADD("Target: (unresolved)");
        }
        break;
    case FI_OTHER:
        if (S_ISCHR(fi->st.st_mode) || S_ISBLK(fi->st.st_mode)) {
            ADD("Device id: %u,%u", major(fi->st.st_rdev), minor(fi->st.st_rdev));
        }
        break;
    case FI_FILE:
        break;
    }

#undef ADD
    return n;
}
