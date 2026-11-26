#ifndef FILO_GFX_TEXT_H
#define FILO_GFX_TEXT_H

#include "config.h"
#include "gfx/renderer2d.h"

#include <stdint.h>

typedef struct {
    float u0, v0, u1, v1;
    float w, h;
    float xoff, yoff;
    float advance;
} Glyph;

typedef struct Font {
    Glyph glyphs[95];
    float white_u, white_v;
    float ascent, descent, line_gap;
    float px;
    uint8_t *cpu;
} Font;

[[nodiscard]] int font_build(Font *f, float px);
float text_measure(const Font *f, const char *s);
float text_draw_limit(Batch *b, const Font *f, float x, float baseline, const char *s, uint32_t color, float right);
float text_draw(Batch *b, const Font *f, float x, float baseline,
                const char *s, uint32_t color);

#endif
