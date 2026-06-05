# gfx/renderer2d — batched quads

**Module:** `src/gfx/renderer2d.{c,h}`
**Decisions:** D8, D9, D10, D11 (see [`spec/README.md`](../README.md))

The 2D drawing API the UI calls. Exposes `draw_rect()` (colored) and
`draw_glyph()` (textured), accumulates all quads for a frame into the mapped
vertex ring, and emits a single draw call. One pipeline, one batch (D12).

## Vertex format (D10, D11)

```c
// gfx/renderer2d.h
typedef struct {
    float    pos[2];       // window pixels
    float    uv[2];        // atlas UV, normalized 0..1
    uint32_t color;        // packed R8G8B8A8_UNORM
} Vertex;
static_assert(sizeof(Vertex)       == 20, "unexpected padding in Vertex");
static_assert(offsetof(Vertex, uv) ==  8, "uv offset must match attribute desc");

static inline uint32_t rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return (uint32_t)r | (uint32_t)g << 8 | (uint32_t)b << 16 | (uint32_t)a << 24;
}
```

A quad = **6 vertices** (two triangles), **no index buffer** (D11). Memory is
trivial at this scale and one `vkCmdDraw` covers the whole UI.

## Frame batch state

The CPU writes directly into the current frame's mapped buffer; `count` tracks
how many vertices have been emitted this frame.

```c
typedef struct {
    Vertex  *out;          // = vk_pipeline.mapped[frame]  (write forward-only!)
    uint32_t count;        // vertices emitted this frame
    uint32_t cap;          // = MAX_VISIBLE_QUADS * 6
    // atlas metrics needed to turn pixel rects into UVs:
    float    white_u, white_v;   // the reserved white texel (text.md)
    float    atlas_w, atlas_h;
} Batch;
```

## API

```c
void r2d_begin(Batch *b, uint32_t frame);     // out = mapped[frame]; count = 0
void r2d_draw_rect (Batch *b, float x, float y, float w, float h, uint32_t color);
void r2d_draw_glyph(Batch *b, float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1, uint32_t color);
uint32_t r2d_end(Batch *b);                   // returns vertex count for vkCmdDraw
```

### Implementation

Both primitives funnel through one quad emitter; the only difference is the UVs —
a rect samples the single white texel (white × color = color, D12), a glyph
samples its atlas sub-rectangle.

```c
static void emit_quad(Batch *b, float x, float y, float w, float h,
                      float u0, float v0, float u1, float v1, uint32_t c) {
    if (b->count + 6 > b->cap) return;        // D8: clamp on overflow (viewport-bounded)
    Vertex *v = b->out + b->count;
    float x1 = x + w, y1 = y + h;
    // two triangles: (x,y)(x1,y)(x1,y1) and (x1,y1)(x,y1)(x,y)
    v[0]=(Vertex){{x ,y },{u0,v0},c};  v[1]=(Vertex){{x1,y },{u1,v0},c};
    v[2]=(Vertex){{x1,y1},{u1,v1},c};  v[3]=(Vertex){{x1,y1},{u1,v1},c};
    v[4]=(Vertex){{x ,y1},{u0,v1},c};  v[5]=(Vertex){{x ,y },{u0,v0},c};
    b->count += 6;
}

void r2d_draw_rect(Batch *b, float x, float y, float w, float h, uint32_t c) {
    emit_quad(b, x, y, w, h, b->white_u, b->white_v, b->white_u, b->white_v, c);
}

void r2d_draw_glyph(Batch *b, float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1, uint32_t c) {
    emit_quad(b, x, y, w, h, u0, v0, u1, v1, c);
}

uint32_t r2d_end(Batch *b) { return b->count; }
```

> `r2d_*` writes only forward into `b->out` (the write-combined mapped ring) and
> never reads it back (D17).

## Where the batch comes from (D8) — fixed buffer, variable fill

The buffer is allocated **once** (vk_pipeline.md) at `MAX_VISIBLE_QUADS`. The
count of quads emitted varies per frame; the buffer never resizes. Navigating
from a 3-file dir to a 300k-file dir changes only `b->count` and the scroll
range — not a single allocation (D8, D9).

## Geometry build + record (called by `render_frame`, vk_context.md)

```c
uint32_t build_geometry(uint32_t frame) {
    Batch b; r2d_begin(&b, frame);
    listview_emit(&b, &app);        // ui/listview.md: only VISIBLE rows -> quads (D9)
    return r2d_end(&b);             // vertex count
}

void record_commands(VkContext *c, uint32_t f, uint32_t img, uint32_t vcount) {
    vkBeginCommandBuffer(c->cmd[f], ...);
    VkClearValue clear = {{{ bg_r, bg_g, bg_b, 1.0f }}};
    vkCmdBeginRenderPass(c->cmd[f], &(VkRenderPassBeginInfo){
        .renderPass = pl->render_pass, .framebuffer = c->framebuffers[img],
        .renderArea = {{0,0}, c->extent}, .clearValueCount = 1, .pClearValues = &clear,
    }, VK_SUBPASS_CONTENTS_INLINE);

    set_dynamic_viewport_scissor(c->cmd[f], c->extent);     // dynamic state (D22)
    vkCmdBindPipeline(c->cmd[f], GRAPHICS, pl->pipeline);
    vkCmdBindDescriptorSets(c->cmd[f], GRAPHICS, pl->pipeline_layout,
                            0, 1, &pl->atlas_set, 0, NULL);  // bound ONCE (D12)

    PushConstants pc; ortho_pixels_to_ndc(pc.mvp, c->extent.width, c->extent.height);
    vkCmdPushConstants(c->cmd[f], pl->pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT,
                       0, sizeof pc, &pc);                   // D13

    VkDeviceSize off = 0;
    vkCmdBindVertexBuffers(c->cmd[f], 0, 1, &pl->vbuf[f], &off);
    vkCmdDraw(c->cmd[f], vcount, 1, 0, 0);                   // ONE draw call (D12)

    vkCmdEndRenderPass(c->cmd[f]);
    vkEndCommandBuffer(c->cmd[f]);
}
```

## Projection (D13)

Pixel coordinates (top-left origin, y-down) → Vulkan NDC. Built per frame (cheap)
or whenever `extent` changes.

```c
// column-major mat4; maps [0,w]×[0,h] -> [-1,1]×[-1,1], y flipped for Vulkan
void ortho_pixels_to_ndc(float m[16], float w, float h) {
    memset(m, 0, 16 * sizeof(float));
    m[0]  =  2.0f / w;
    m[5]  =  2.0f / h;     // (positive: y already points down in pixel space -> matches NDC y-down)
    m[10] =  1.0f;
    m[12] = -1.0f;
    m[13] = -1.0f;
    m[15] =  1.0f;
}
```

> The exact y sign depends on the chosen pixel-space convention; pin it with a
> visual check at M3 (a rect at (0,0) must appear top-left).

## Public interface

```c
void r2d_begin(Batch *b, uint32_t frame);
void r2d_draw_rect (Batch *b, float x, float y, float w, float h, uint32_t color);
void r2d_draw_glyph(Batch *b, float x, float y, float w, float h,
                    float u0, float v0, float u1, float v1, uint32_t color);
uint32_t r2d_end(Batch *b);
```
