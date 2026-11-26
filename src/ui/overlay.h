#ifndef FILO_UI_OVERLAY_H
#define FILO_UI_OVERLAY_H

#include "gfx/renderer2d.h"
#include "gfx/text.h"
#include "ui/app.h"

bool overlay_active(const App *app);
void overlay_confirm_delete(App *app);
void overlay_open_menu(App *app, double mx, double my);
bool overlay_consume_click(App *app, double mx, double my);
bool overlay_scroll(App *app, double mx, double my, double dx, double dy);
bool overlay_dock_hit(double mx, double my);
void overlay_confirm(App *app);
void overlay_close(App *app);
void overlay_emit(Batch *b, App *app, const Font *font);

#endif
