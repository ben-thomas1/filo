#ifndef FILO_UI_LISTVIEW_H
#define FILO_UI_LISTVIEW_H

#include "gfx/renderer2d.h"
#include "gfx/text.h"
#include "ui/app.h"

#include <stddef.h>

typedef struct {
    float row_h;
    float x_name;
    float x_size;
    float x_date;
    float top;
    float viewport_w;
    float viewport_h;
} ListLayout;

void listview_set_layout(ListLayout layout);
ListLayout listview_layout(void);

void listview_emit(Batch *b, App *app);
void listview_emit_text(Batch *b, App *app, const Font *font);
ptrdiff_t listview_hit(const App *app, double mx, double my);
void listview_scroll(App *app, double dy_px);
void listview_move_cursor(App *app, ptrdiff_t delta);
void listview_click(App *app, double mx, double my, bool shift, bool ctrl);
void listview_activate(App *app, size_t i);

#endif
