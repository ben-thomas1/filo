#include "gfx/renderer2d.h"

#include <assert.h>
#include <math.h>
#include <stddef.h>

static bool feq(float a, float b) {
    return fabsf(a - b) < 0.0001f;
}

int main(void) {
    static_assert(sizeof(Vertex) == 20);
    static_assert(offsetof(Vertex, uv) == 8);
    assert(rgba(1, 2, 3, 4) == 0x04030201u);

    Vertex verts[12] = {};
    Batch b = {
        .out = verts,
        .cap = 12,
        .white_u = 0.5f,
        .white_v = 0.25f,
    };

    r2d_begin(&b, 0);
    r2d_draw_rect(&b, 10.0f, 20.0f, 30.0f, 40.0f, rgba(255, 0, 0, 255));
    assert(r2d_end(&b) == 6);
    assert(feq(verts[0].pos[0], 10.0f));
    assert(feq(verts[0].pos[1], 20.0f));
    assert(feq(verts[2].pos[0], 40.0f));
    assert(feq(verts[2].pos[1], 60.0f));
    assert(feq(verts[0].uv[0], 0.5f));
    assert(feq(verts[0].uv[1], 0.25f));

    r2d_draw_glyph(&b, 1.0f, 2.0f, 3.0f, 4.0f, 0.1f, 0.2f, 0.3f, 0.4f, 7);
    assert(r2d_end(&b) == 12);
    assert(feq(verts[6].uv[0], 0.1f));
    assert(feq(verts[8].uv[0], 0.3f));

    r2d_draw_rect(&b, 0.0f, 0.0f, 1.0f, 1.0f, 0);
    assert(r2d_end(&b) == 12);

    float m[16];
    ortho_pixels_to_ndc(m, 100.0f, 50.0f);
    assert(feq(m[0], 0.02f));
    assert(feq(m[5], 0.04f));
    assert(feq(m[12], -1.0f));
    assert(feq(m[13], -1.0f));
    assert(feq(m[15], 1.0f));

    return 0;
}
