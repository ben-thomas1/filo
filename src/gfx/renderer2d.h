#ifndef FILO_GFX_RENDERER2D_H
#define FILO_GFX_RENDERER2D_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    float pos[2];
    float uv[2];
    uint32_t color;
} Vertex;

static_assert(sizeof(Vertex) == 20, "unexpected padding in Vertex");
static_assert(offsetof(Vertex, uv) == 8, "uv offset must match attribute desc");

typedef struct {
    Vertex *out;
    uint32_t count;
    uint32_t cap;
    float white_u;
    float white_v;
    float atlas_w;
    float atlas_h;
} Batch;

static inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (uint32_t)r |
           ((uint32_t)g << 8) |
           ((uint32_t)b << 16) |
           ((uint32_t)a << 24);
}

void r2d_begin(Batch *b, uint32_t frame);
void r2d_draw_rect(Batch *b, float x, float y, float w, float h, uint32_t color);
void r2d_draw_glyph(Batch *b, float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1, uint32_t color);
uint32_t r2d_end(Batch *b);
void ortho_pixels_to_ndc(float m[16], float w, float h);

#endif
