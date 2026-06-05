# gfx/text — stb_truetype atlas + string measure/draw

**Module:** `src/gfx/text.{c,h}`
**Decisions:** D12, D18, D20 (see [`spec/README.md`](../README.md))

Owns the glyph atlas: rasterizes the embedded font into one texture at startup,
records per-glyph metrics, and turns strings into `r2d_draw_glyph` calls. This is
the iterated, feel-defining part of the project (per DESIGN §4).

> `text.c` is the **single** translation unit that defines
> `STB_TRUETYPE_IMPLEMENTATION`; everyone else includes only the declarations.

## Embedded assets (D20)

```c
// text.c
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

static const unsigned char font_ttf[] = {
#embed "font.ttf"
};
```

No generator step, no runtime font path: the bytes are in the binary.

## Atlas layout (D12, D18)

One `R8_UNORM` texture (`ATLAS_W × ATLAS_H`), single channel = 8-bit coverage.
ASCII (0x20–0x7E) baked at startup. A **1×1 white texel is reserved** so colored
rects can sample it (white × color = color) and share the one batch (D12).

```
atlas (R8)
┌─┬───────────────────────────────────┐
│W│ space ! " # $ … glyph rasters …    │   W = reserved white texel (coverage = 255)
├─┴───────────────────────────────────┤
│  … packed row by row …               │
└──────────────────────────────────────┘
```

Per-glyph metrics (UVs are normalized for the `vec2 uv` vertex field, D11):

```c
// text.h
typedef struct {
    float u0, v0, u1, v1;   // atlas UV rect (normalized 0..1)
    float w, h;             // bitmap size in pixels
    float xoff, yoff;       // bearing: offset from the pen origin to the bitmap top-left
    float advance;          // pen advance to the next glyph
} Glyph;

typedef struct {
    Glyph    glyphs[95];    // ASCII 0x20..0x7E
    float    white_u, white_v;
    float    ascent, descent, line_gap;   // scaled font vertical metrics
    float    px;            // pixel size the atlas was rasterized at
    uint8_t *cpu;           // ATLAS_W*ATLAS_H staging bytes (in per-startup scratch)
} Font;
```

## Build (startup, once)

```c
int font_build(Font *f, float px) {
    stbtt_fontinfo info;
    stbtt_InitFont(&info, font_ttf, stbtt_GetFontOffsetForIndex(font_ttf, 0));
    float scale = stbtt_ScaleForPixelHeight(&info, px);
    f->px = px;

    int asc, desc, gap;
    stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
    f->ascent = asc*scale; f->descent = desc*scale; f->line_gap = gap*scale;

    // reserve white texel at (0,0)
    f->cpu[0] = 255;
    f->white_u = 0.5f / ATLAS_W; f->white_v = 0.5f / ATLAS_H;   // sample texel center

    int pen_x = 2, pen_y = 0, row_h = 0;     // simple shelf packer; W occupies col 0
    for (int cp = 0x20; cp <= 0x7E; cp++) {
        int aw, lsb; stbtt_GetCodepointHMetrics(&info, cp, &aw, &lsb);
        int x0,y0,x1,y1; stbtt_GetCodepointBitmapBox(&info, cp, scale, scale, &x0,&y0,&x1,&y1);
        int gw = x1-x0, gh = y1-y0;
        if (pen_x + gw >= ATLAS_W) { pen_x = 0; pen_y += row_h + 1; row_h = 0; }
        // rasterize directly into the atlas at (pen_x, pen_y)
        stbtt_MakeCodepointBitmap(&info, f->cpu + pen_y*ATLAS_W + pen_x,
                                  gw, gh, ATLAS_W, scale, scale, cp);
        Glyph *g = &f->glyphs[cp - 0x20];
        *g = (Glyph){
            .u0 = pen_x/(float)ATLAS_W,      .v0 = pen_y/(float)ATLAS_H,
            .u1 = (pen_x+gw)/(float)ATLAS_W, .v1 = (pen_y+gh)/(float)ATLAS_H,
            .w = gw, .h = gh, .xoff = x0, .yoff = y0, .advance = aw*scale,
        };
        pen_x += gw + 1; if (gh > row_h) row_h = gh;
    }
    return 0;
}
```

## Upload (D18) — staging → device-local, once

The image + its memory are created in [`vk_pipeline.md`](vk_pipeline.md); this is
the one-time copy and layout transition.

```c
void font_upload(Font *f, VkContext *c, VkImage atlas) {
    VkDeviceSize bytes = ATLAS_W * ATLAS_H;
    // staging: HOST_VISIBLE buffer, memcpy f->cpu into it
    VkBuffer staging; VkDeviceMemory smem;
    create_host_visible_buffer(bytes, TRANSFER_SRC_BIT, &staging, &smem);
    void *p; vkMapMemory(c->device, smem, 0, bytes, 0, &p);
    memcpy(p, f->cpu, bytes); vkUnmapMemory(c->device, smem);

    VkCommandBuffer cmd = begin_one_shot(c);
    barrier_image(cmd, atlas, UNDEFINED -> TRANSFER_DST_OPTIMAL);
    vkCmdCopyBufferToImage(cmd, staging, atlas, TRANSFER_DST_OPTIMAL, /* full extent */);
    barrier_image(cmd, atlas, TRANSFER_DST_OPTIMAL -> SHADER_READ_ONLY_OPTIMAL);
    end_one_shot_and_wait(c, cmd);                 // vkQueueWaitIdle — startup, fine to block

    vkDestroyBuffer(c->device, staging, NULL);     // staging lives only for this upload
    vkFreeMemory(c->device, smem, NULL);
    // caller then vkUpdateDescriptorSets(atlas_set, sampler, atlas view)  (D12)
}
```

After this the atlas is `SHADER_READ_ONLY_OPTIMAL` forever; one descriptor set
points at it for the whole program.

## Measure & draw

```c
// width of a string in pixels, for column layout / hit-testing / scrollbars
float text_measure(const Font *f, const char *s);

// emit one quad per glyph into the batch; returns the end pen x
float text_draw(Batch *b, const Font *f, float x, float baseline,
                const char *s, uint32_t color);
```

```c
float text_draw(Batch *b, const Font *f, float x, float baseline,
                const char *s, uint32_t color) {
    for (const unsigned char *p = (const unsigned char*)s; *p; p++) {
        if (*p < 0x20 || *p > 0x7E) continue;          // ASCII only in v1 (D20 deferral)
        const Glyph *g = &f->glyphs[*p - 0x20];
        r2d_draw_glyph(b, x + g->xoff, baseline + g->yoff, g->w, g->h,
                       g->u0, g->v0, g->u1, g->v1, color);
        x += g->advance;                               // (kerning: deferred)
    }
    return x;
}
```

> v1 is ASCII, no kerning pairs, no Unicode (all D20 deferrals). The atlas is
> rasterized at one fixed `px`; HiDPI re-rasterization and zoom are deferred.

## Public interface

```c
[[nodiscard]] int font_build (Font *f, float px);                 // rasterize atlas (startup)
void               font_upload(Font *f, VkContext *c, VkImage atlas);
float              text_measure(const Font *f, const char *s);
float              text_draw  (Batch *b, const Font *f, float x, float baseline,
                               const char *s, uint32_t color);
```
