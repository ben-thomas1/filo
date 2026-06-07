#include "gfx/renderer2d.h"

#include <string.h>

static void emit_quad(Batch *b, float x, float y, float w, float h,
                      float u0, float v0, float u1, float v1, uint32_t color) {
    if (!b || !b->out || b->count + 6 > b->cap) {
        return;
    }

    Vertex *v = b->out + b->count;
    float x1 = x + w;
    float y1 = y + h;

    v[0] = (Vertex){ .pos = { x, y }, .uv = { u0, v0 }, .color = color };
    v[1] = (Vertex){ .pos = { x1, y }, .uv = { u1, v0 }, .color = color };
    v[2] = (Vertex){ .pos = { x1, y1 }, .uv = { u1, v1 }, .color = color };
    v[3] = (Vertex){ .pos = { x1, y1 }, .uv = { u1, v1 }, .color = color };
    v[4] = (Vertex){ .pos = { x, y1 }, .uv = { u0, v1 }, .color = color };
    v[5] = (Vertex){ .pos = { x, y }, .uv = { u0, v0 }, .color = color };

    b->count += 6;
}

void r2d_begin(Batch *b, uint32_t frame) {
    (void)frame;
    if (b) {
        b->count = 0;
    }
}

void r2d_draw_rect(Batch *b, float x, float y, float w, float h, uint32_t color) {
    if (!b) {
        return;
    }
    emit_quad(b, x, y, w, h, b->white_u, b->white_v, b->white_u, b->white_v, color);
}

void r2d_draw_glyph(Batch *b, float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1, uint32_t color) {
    emit_quad(b, x, y, w, h, u0, v0, u1, v1, color);
}

uint32_t r2d_end(Batch *b) {
    return b ? b->count : 0;
}

void ortho_pixels_to_ndc(float m[16], float w, float h) {
    memset(m, 0, 16 * sizeof *m);
    m[0] = 2.0f / w;
    m[5] = 2.0f / h;
    m[10] = 1.0f;
    m[12] = -1.0f;
    m[13] = -1.0f;
    m[15] = 1.0f;
}
