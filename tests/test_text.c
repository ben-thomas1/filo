#include "gfx/text.h"

#include <assert.h>

int main(void) {
    Font font;
    assert(font_build(&font, 16.0f) == 0);
    assert(font.cpu);
    assert(font.cpu[0] == 255);
    assert(font.white_u > 0.0f);
    assert(font.white_v > 0.0f);
    assert(font.ascent > 0.0f);
    assert(text_measure(&font, "abc") > 0.0f);

    Vertex verts[18] = {};
    Batch b = { .out = verts, .cap = 18 };
    r2d_begin(&b, 0);
    float end = text_draw(&b, &font, 0.0f, font.ascent, "abc", rgba(255, 255, 255, 255));
    assert(end > 0.0f);
    assert(r2d_end(&b) > 0);

    return 0;
}
