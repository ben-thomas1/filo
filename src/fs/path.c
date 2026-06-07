#include "fs/path.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void append_component(char out[PATH_MAX], size_t *len, const char *start, size_t n) {
    if (n == 0) {
        return;
    }

    if (*len == 0) {
        if (n >= PATH_MAX) {
            n = PATH_MAX - 1;
        }
        memcpy(out, start, n);
        *len = n;
        out[*len] = '\0';
        return;
    }

    if (*len > 0 && out[*len - 1] != '/') {
        if (*len + 1 >= PATH_MAX) {
            return;
        }
        out[(*len)++] = '/';
    }

    size_t room = PATH_MAX - 1 - *len;
    if (n > room) {
        n = room;
    }
    memcpy(out + *len, start, n);
    *len += n;
    out[*len] = '\0';
}

void path_join(char out[PATH_MAX], const char *dir, const char *name) {
    size_t dl = strlen(dir);
    bool sep = (dl > 0 && dir[dl - 1] == '/');
    snprintf(out, PATH_MAX, "%s%s%s", dir, sep ? "" : "/", name);
}

void path_normalize(char out[PATH_MAX], const char *in) {
    const bool absolute = in[0] == '/';
    const char *components[PATH_MAX / 2];
    size_t lengths[PATH_MAX / 2];
    size_t n_components = 0;

    const char *p = in;
    while (*p) {
        while (*p == '/') {
            p++;
        }
        const char *start = p;
        while (*p && *p != '/') {
            p++;
        }
        size_t len = (size_t)(p - start);
        if (len == 0 || (len == 1 && start[0] == '.')) {
            continue;
        }
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            if (n_components > 0 &&
                !(lengths[n_components - 1] == 2 &&
                  components[n_components - 1][0] == '.' &&
                  components[n_components - 1][1] == '.')) {
                n_components--;
            } else if (!absolute && n_components < sizeof components / sizeof components[0]) {
                components[n_components] = start;
                lengths[n_components++] = len;
            }
            continue;
        }
        if (n_components < sizeof components / sizeof components[0]) {
            components[n_components] = start;
            lengths[n_components++] = len;
        }
    }

    size_t out_len = 0;
    if (absolute) {
        out[out_len++] = '/';
        out[out_len] = '\0';
    } else {
        out[0] = '\0';
    }

    for (size_t i = 0; i < n_components; i++) {
        append_component(out, &out_len, components[i], lengths[i]);
    }

    if (out_len == 0) {
        snprintf(out, PATH_MAX, "%s", absolute ? "/" : ".");
    }
}

int path_canonical(char out[PATH_MAX], const char *in) {
    return realpath(in, out) ? 0 : -1;
}

void path_parent(char out[PATH_MAX], const char *in) {
    char norm[PATH_MAX];
    path_normalize(norm, in);

    size_t len = strlen(norm);
    if (len == 0 || strcmp(norm, "/") == 0) {
        snprintf(out, PATH_MAX, "/");
        return;
    }

    while (len > 1 && norm[len - 1] == '/') {
        norm[--len] = '\0';
    }

    char *slash = strrchr(norm, '/');
    if (!slash) {
        snprintf(out, PATH_MAX, ".");
        return;
    }
    if (slash == norm) {
        snprintf(out, PATH_MAX, "/");
        return;
    }

    *slash = '\0';
    snprintf(out, PATH_MAX, "%s", norm);
}

const char *path_basename(const char *in) {
    size_t len = strlen(in);
    while (len > 1 && in[len - 1] == '/') {
        len--;
    }
    if (len == 1 && in[0] == '/') {
        return in;
    }

    const char *end = in + len;
    const char *p = end;
    while (p > in && p[-1] != '/') {
        p--;
    }
    return p;
}
