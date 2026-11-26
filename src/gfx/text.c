#include "gfx/text.h"
#include "fs/preview.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include <errno.h>
#include <string.h>

static const unsigned char font_ttf[] = {
#embed "font.ttf"
};

static uint8_t atlas_pixels[ATLAS_W * ATLAS_H];

int font_build(Font *f, float px) {
    if (!f || px <= 0.0f) {
        errno = EINVAL;
        return -1;
    }

    *f = (Font){ .cpu = atlas_pixels, .px = px };
    memset(atlas_pixels, 0, sizeof atlas_pixels);

    stbtt_fontinfo info;
    int offset = stbtt_GetFontOffsetForIndex(font_ttf, 0);
    if (!stbtt_InitFont(&info, font_ttf, offset)) {
        errno = EINVAL;
        return -1;
    }

    float scale = stbtt_ScaleForPixelHeight(&info, px);
    int asc = 0;
    int desc = 0;
    int gap = 0;
    stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
    f->ascent = (float)asc * scale;
    f->descent = (float)desc * scale;
    f->line_gap = (float)gap * scale;

    atlas_pixels[0] = 255;
    f->white_u = 0.5f / (float)ATLAS_W;
    f->white_v = 0.5f / (float)ATLAS_H;

    int pen_x = 2;
    int pen_y = 1;
    int row_h = 0;

    for (int cp = 0x20; cp <= 0x7e; cp++) {
        int aw = 0;
        int lsb = 0;
        int x0 = 0;
        int y0 = 0;
        int x1 = 0;
        int y1 = 0;
        stbtt_GetCodepointHMetrics(&info, cp, &aw, &lsb);
        stbtt_GetCodepointBitmapBox(&info, cp, scale, scale, &x0, &y0, &x1, &y1);

        int gw = x1 - x0;
        int gh = y1 - y0;
        if (pen_x + gw + 1 >= ATLAS_W) {
            pen_x = 1;
            pen_y += row_h + 1;
            row_h = 0;
        }
        if (pen_y + gh + 1 >= ATLAS_H - THUMB_SIZE) {
            errno = ENOMEM;
            return -1;
        }

        if (gw > 0 && gh > 0) {
            stbtt_MakeCodepointBitmap(&info,
                                      atlas_pixels + (size_t)pen_y * ATLAS_W + pen_x,
                                      gw, gh, ATLAS_W, scale, scale, cp);
        }

        Glyph *g = &f->glyphs[cp - 0x20];
        *g = (Glyph){
            .u0 = (float)pen_x / (float)ATLAS_W,
            .v0 = (float)pen_y / (float)ATLAS_H,
            .u1 = (float)(pen_x + gw) / (float)ATLAS_W,
            .v1 = (float)(pen_y + gh) / (float)ATLAS_H,
            .w = (float)gw,
            .h = (float)gh,
            .xoff = (float)x0,
            .yoff = (float)y0,
            .advance = (float)aw * scale,
        };

        pen_x += gw + 1;
        if (gh > row_h) {
            row_h = gh;
        }
    }

    return 0;
}

float text_measure(const Font *f, const char *s) {
    if (!f || !s) {
        return 0.0f;
    }

    float x = 0.0f;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p < 0x20 || *p > 0x7e) {
            continue;
        }
        x += f->glyphs[*p - 0x20].advance;
    }
    return x;
}

float text_draw_limit(Batch *b, const Font *f, float x, float baseline,
                      const char *s, uint32_t color, float right) {
    if (!b || !f || !s) {
        return x;
    }

    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p < 0x20 || *p > 0x7e) {
            continue;
        }
        const Glyph *g = &f->glyphs[*p - 0x20];
        if (x + g->xoff + g->w > right) { break; }
        if (g->w > 0.0f && g->h > 0.0f) {
            r2d_draw_glyph(b, x + g->xoff, baseline + g->yoff, g->w, g->h,
                           g->u0, g->v0, g->u1, g->v1, color);
        }
        x += g->advance;
    }
    return x;
}

float text_draw(Batch *b, const Font *f, float x, float baseline, const char *s, uint32_t color) {
    return text_draw_limit(b, f, x, baseline, s, color, 1e30f);
}
