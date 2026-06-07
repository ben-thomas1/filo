#ifndef FILO_FS_ENTRY_H
#define FILO_FS_ENTRY_H

#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

typedef enum {
    ENTRY_FILE,
    ENTRY_DIR,
    ENTRY_OTHER,
} EntryType;

typedef struct {
    char *name;
    off_t size;
    time_t mtime;
    mode_t mode;
    EntryType type;
    bool is_symlink;
    bool selected;
} Entry;

#endif
