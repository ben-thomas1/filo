#ifndef FILO_UI_FAVOURITES_H
#define FILO_UI_FAVOURITES_H

#include "config.h"
#include "gfx/renderer2d.h"
#include "gfx/text.h"
#include "ui/app.h"

#include <limits.h>
#include <stddef.h>

#define FAV_ROW_H 26
#define FAV_HEADER_H 28

typedef struct {
    char name[256];
    char path[PATH_MAX];
} Favourite;

typedef struct {
    Favourite items[MAX_FAV];
    size_t n;
} Favourites;

extern Favourites favourites;

void favourites_load(Favourites *f);
void favourites_add(Favourites *f, const char *path);
void favourites_remove(Favourites *f, size_t index);
void favourites_set_band(float top, float height);
bool favourites_band_contains(double mx, double my);
ptrdiff_t favourites_hit(const Favourites *f, double mx, double my);
void favourites_emit(Batch *b, const Favourites *f, const App *app, const Font *font);

#endif
