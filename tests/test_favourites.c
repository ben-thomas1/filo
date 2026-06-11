#include "ui/favourites.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool has(const Favourites *f, const char *name) {
    for (size_t i = 0; i < f->n; i++) {
        if (strcmp(f->items[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

int main(void) {
    char tmpl[] = "/tmp/filo-test-fav-XXXXXX";
    assert(mkdtemp(tmpl));
    assert(setenv("FILO_CONFIG_DIR", tmpl, 1) == 0);

    /* first run seeds defaults */
    Favourites f;
    favourites_load(&f);
    assert(has(&f, "Root"));
    assert(has(&f, "Trash"));
    size_t base = f.n;

    /* add + dedup */
    favourites_add(&f, "/tmp");
    assert(f.n == base + 1);
    assert(has(&f, "tmp"));
    favourites_add(&f, "/tmp");
    assert(f.n == base + 1);

    /* persistence round-trip */
    Favourites g;
    favourites_load(&g);
    assert(g.n == f.n);
    assert(has(&g, "tmp"));

    /* remove persists */
    size_t before = f.n;
    favourites_remove(&f, 0);
    assert(f.n == before - 1);
    Favourites h;
    favourites_load(&h);
    assert(h.n == before - 1);

    /* band + hit mapping */
    favourites_set_band(0.0f, 1000.0f);
    assert(favourites_hit(&f, 5.0, 10.0) == -1);                 /* header */
    assert(favourites_hit(&f, 5.0, (double)FAV_HEADER_H + 5.0) == 0);

    char file[PATH_MAX];
    snprintf(file, sizeof file, "%s/favourites", tmpl);
    assert(unlink(file) == 0);
    assert(rmdir(tmpl) == 0);
    return 0;
}
