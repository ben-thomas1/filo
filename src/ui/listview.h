#ifndef FILO_UI_LISTVIEW_H
#define FILO_UI_LISTVIEW_H

#include "gfx/renderer2d.h"
#include "gfx/text.h"
#include "ui/app.h"

#include <stddef.h>

typedef struct {
    float row_h;
    float x0;
    float right;
    float x_name;
    float x_size;
    float x_date;
    float top;
    float viewport_w;
    float viewport_h;
    float dock_w;
    float preview_h;
} ListLayout;

typedef enum {
    LIST_BUTTON_NONE,
    LIST_BUTTON_BACK,
    LIST_BUTTON_FORWARD,
    LIST_BUTTON_UP,
    LIST_BUTTON_HOME,
    LIST_BUTTON_REFRESH,
    LIST_BUTTON_HIDDEN,
    LIST_BUTTON_SEARCH,
    LIST_BUTTON_DELETE,
} ListButton;

void listview_set_layout(ListLayout layout);
ListLayout listview_layout(void);

void listview_emit(Batch *b, App *app);
void listview_emit_rows(Batch *b, App *app, const Font *font);
void listview_emit_text(Batch *b, App *app, const Font *font);
ListButton listview_button_hit(const App *app, double mx, double my);
void listview_breadcrumb_click(App *app, const Font *font, double mx);
bool listview_path_hit(const App *app, double mx, double my);
ptrdiff_t listview_hit(const App *app, double mx, double my);
bool listview_tab_click(App *app, double mx, double my);
void listview_scroll(App *app, double dy_px);
void listview_move_cursor(App *app, ptrdiff_t delta);
void listview_page(App *app, ptrdiff_t pages);
void listview_click(App *app, double mx, double my, bool shift, bool ctrl);
void listview_activate(App *app, size_t i);

#endif
