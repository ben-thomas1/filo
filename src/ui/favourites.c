#include "ui/favourites.h"

#include "fs/ops.h"
#include "fs/path.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Favourites favourites;

enum {
    FAV_PAD = 8,
};

enum {
    COL_FAV_BG = 0xff242424u,
    COL_FAV_HDR = 0xff7f8c8du,
    COL_FAV_TEXT = 0xffe7e0d0u,
    COL_FAV_HOVER = 0x22ffffffu,
    COL_FAV_DROP = 0x663f8cffu,
    COL_FAV_DIVIDER = 0xff000000u,
};

static float g_fav_top;
static float g_fav_h;

static void config_dir(char out[PATH_MAX]) {
    const char *dir = getenv("FILO_CONFIG_DIR");
    if (dir && dir[0]) {
        snprintf(out, PATH_MAX, "%s", dir);
        return;
    }
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0]) {
        snprintf(out, PATH_MAX, "%s/filo", xdg);
        return;
    }
    const char *home = getenv("HOME");
    if (home && home[0]) {
        snprintf(out, PATH_MAX, "%s/.config/filo", home);
        return;
    }
    snprintf(out, PATH_MAX, "/tmp/filo-config");
}

static void config_file(char out[PATH_MAX]) {
    char dir[PATH_MAX];
    config_dir(dir);
    snprintf(out, PATH_MAX, "%s/favourites", dir);
}

static void derive_name(const char *path, char out[256]) {
    if (strcmp(path, "/") == 0) {
        snprintf(out, 256, "Root");
        return;
    }
    snprintf(out, 256, "%s", path_basename(path));
}

static void add_named(Favourites *f, const char *name, const char *path) {
    if (f->n >= MAX_FAV) {
        return;
    }
    for (size_t i = 0; i < f->n; i++) {
        if (strcmp(f->items[i].path, path) == 0) {
            return;
        }
    }
    Favourite *fav = &f->items[f->n++];
    snprintf(fav->name, sizeof fav->name, "%s", name);
    snprintf(fav->path, sizeof fav->path, "%s", path);
}

static void favourites_save(const Favourites *f) {
    char dir[PATH_MAX];
    config_dir(dir);
    (void)fs_mkdirs(dir);

    char file[PATH_MAX];
    snprintf(file, sizeof file, "%s/favourites", dir);
    FILE *fp = fopen(file, "w");
    if (!fp) {
        return;
    }
    for (size_t i = 0; i < f->n; i++) {
        fprintf(fp, "%s\t%s\n", f->items[i].name, f->items[i].path);
    }
    fclose(fp);
}

void favourites_load(Favourites *f) {
    if (!f) {
        return;
    }
    f->n = 0;

    char file[PATH_MAX];
    config_file(file);
    FILE *fp = fopen(file, "r");
    if (fp) {
        char line[PATH_MAX + 300];
        while (fgets(line, sizeof line, fp) && f->n < MAX_FAV) {
            char *nl = strchr(line, '\n');
            if (nl) {
                *nl = '\0';
            }
            char *tab = strchr(line, '\t');
            if (!tab) {
                continue;
            }
            *tab = '\0';
            add_named(f, line, tab + 1);
        }
        fclose(fp);
        return;
    }

    const char *home = getenv("HOME");
    if (home && home[0]) {
        add_named(f, "Home", home);
    }
    add_named(f, "Root", "/");
    char trash[PATH_MAX];
    app_trash_dir(trash);
    add_named(f, "Trash", trash);
    favourites_save(f);
}

void favourites_add(Favourites *f, const char *path) {
    if (!f || !path) {
        return;
    }
    char name[256];
    derive_name(path, name);
    size_t before = f->n;
    add_named(f, name, path);
    if (f->n != before) {
        favourites_save(f);
    }
}

void favourites_remove(Favourites *f, size_t index) {
    if (!f || index >= f->n) {
        return;
    }
    memmove(&f->items[index], &f->items[index + 1],
            (f->n - index - 1) * sizeof(Favourite));
    f->n--;
    favourites_save(f);
}

void favourites_set_band(float top, float height) {
    g_fav_top = top;
    g_fav_h = height;
}

bool favourites_band_contains(double mx, double my) {
    return mx >= 0.0 && mx < TREE_W && my >= g_fav_top && my < g_fav_top + g_fav_h;
}

ptrdiff_t favourites_hit(const Favourites *f, double mx, double my) {
    if (!f || !favourites_band_contains(mx, my)) {
        return -1;
    }
    double rows_top = g_fav_top + FAV_HEADER_H;
    if (my < rows_top) {
        return -1;  // header
    }
    size_t idx = (size_t)((my - rows_top) / FAV_ROW_H);
    return idx < f->n ? (ptrdiff_t)idx : -1;
}

void favourites_emit(Batch *b, const Favourites *f, const App *app, const Font *font) {
    if (!b || !f || !app || !font) {
        return;
    }

    r2d_draw_rect(b, 0.0f, g_fav_top, (float)TREE_W, g_fav_h, COL_FAV_BG);
    r2d_draw_rect(b, 0.0f, g_fav_top + g_fav_h - 2.0f, (float)TREE_W, 2.0f,
                  COL_FAV_DIVIDER);  // separator between favourites box and tree
    float hb = g_fav_top + (FAV_HEADER_H - font->px) * 0.5f + font->ascent;
    text_draw(b, font, FAV_PAD, hb, "Favourites", COL_FAV_HDR);

    float bottom = g_fav_top + g_fav_h;
    for (size_t i = 0; i < f->n; i++) {
        float y = g_fav_top + FAV_HEADER_H + (float)i * FAV_ROW_H;
        if (y + FAV_ROW_H > bottom) {
            break;  // clip to band
        }
        bool hover = app->mouse_x >= 0 && app->mouse_x < TREE_W &&
                     app->mouse_y >= y && app->mouse_y < y + FAV_ROW_H;
        if (hover) {
            r2d_draw_rect(b, 0.0f, y, (float)TREE_W, FAV_ROW_H,
                          app->drag.active ? COL_FAV_DROP : COL_FAV_HOVER);
        }
        float base = y + (FAV_ROW_H - font->px) * 0.5f + font->ascent;
        text_draw(b, font, FAV_PAD + 4.0f, base, f->items[i].name, COL_FAV_TEXT);
    }
}
