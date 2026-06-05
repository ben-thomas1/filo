# gfx/vk_pipeline — render pass, pipeline, descriptors, GPU memory

**Module:** `src/gfx/vk_pipeline.{c,h}`
**Decisions:** D11, D12, D13, D14, D17, D18, D19, D20 (see [`spec/README.md`](../README.md))

Builds the static rendering objects (render pass, descriptor/pipeline layouts,
the single graphics pipeline) and owns **all GPU memory allocation** — the
dynamic vertex ring and the atlas image's backing memory.

## Owned state

```c
// gfx/vk_pipeline.h
typedef struct {
    VkRenderPass          render_pass;
    VkDescriptorSetLayout set_layout;     // binding 0: combined image sampler (the atlas)
    VkPipelineLayout      pipeline_layout;
    VkPipeline            pipeline;        // the ONE pipeline (D12)

    VkDescriptorPool      desc_pool;
    VkDescriptorSet       atlas_set;       // ONE set, bound once per frame (D12)
    VkSampler             sampler;

    // dynamic vertex ring (D17) — one buffer per frame-in-flight (D16)
    VkBuffer       vbuf[MAX_FRAMES_IN_FLIGHT];
    VkDeviceMemory vmem;                    // one allocation, sub-divided into the N buffers
    void          *mapped[MAX_FRAMES_IN_FLIGHT];   // persistent map pointers (D17)
} VkPipeline;
```

## Render pass (D14)

One color attachment, no depth, single-sample.

```c
VkAttachmentDescription color = {
    .format         = swapchain_format,
    .samples        = VK_SAMPLE_COUNT_1_BIT,        // D14: no MSAA
    .loadOp         = VK_ATTACHMENT_LOAD_OP_CLEAR,  // we cover the FB; DONT_CARE also valid
    .storeOp        = VK_ATTACHMENT_STORE_OP_STORE,
    .initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED,
    .finalLayout    = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
};
// 1 subpass, 1 color ref, NO depth attachment (D14: 2D painter's order)
```

## Layouts (D12, D13)

```c
// descriptor set layout: just the atlas, in the fragment stage
VkDescriptorSetLayoutBinding b0 = {
    .binding = 0, .descriptorCount = 1,
    .descriptorType   = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
    .stageFlags       = VK_SHADER_STAGE_FRAGMENT_BIT,
};

// pipeline layout: that set + the projection push constant (D13)
VkPushConstantRange pc = {
    .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
    .offset = 0, .size = sizeof(PushConstants),      // 64 B; static_assert <= 128
};
// NO uniform buffer anywhere (D13).
```

## Vertex input (D11)

The 20-byte vertex; color auto-unpacks to a normalized `vec4` (D10) via the
attribute format — no manual unpack in the shader.

```c
VkVertexInputBindingDescription bind = {
    .binding = 0, .stride = sizeof(Vertex), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
};
VkVertexInputAttributeDescription attrs[] = {
    { .location=0, .binding=0, .format=VK_FORMAT_R32G32_SFLOAT,   .offset=offsetof(Vertex,pos)   },
    { .location=1, .binding=0, .format=VK_FORMAT_R32G32_SFLOAT,   .offset=offsetof(Vertex,uv)    },
    { .location=2, .binding=0, .format=VK_FORMAT_R8G8B8A8_UNORM,  .offset=offsetof(Vertex,color) }, // -> vec4
};
```

## Pipeline (D14, D19, D22)

```
topology        = TRIANGLE_LIST       (6 verts/quad, no index buffer — D11)
viewport/scissor= DYNAMIC             (so resize needn't rebuild the pipeline — D22)
rasterizer      = fill, no cull, CCW
depth/stencil   = DISABLED            (D14)
multisample     = 1 sample            (D14)
blend           = ENABLED:            (D19, for glyph coverage AA)
    srcColor = SRC_ALPHA, dstColor = ONE_MINUS_SRC_ALPHA, op = ADD
    srcAlpha = ONE,       dstAlpha = ONE_MINUS_SRC_ALPHA, op = ADD
```

Shader modules come from `#embed`'d SPIR-V (D20):

```c
// vk_pipeline.c
static const unsigned char quad_vert_spv[] = {
#embed "quad.vert.spv"
};
static const unsigned char quad_frag_spv[] = {
#embed "quad.frag.spv"
};
static_assert(sizeof(quad_vert_spv) % 4 == 0, "SPIR-V must be word-sized");
static_assert(sizeof(quad_frag_spv) % 4 == 0, "SPIR-V must be word-sized");

VkShaderModuleCreateInfo vmi = {
    .codeSize = sizeof quad_vert_spv,
    .pCode    = (const uint32_t *)quad_vert_spv,
};
```

The shaders themselves (compiled by `glslc` per [`platform.md`](../platform/platform.md)):

```glsl
// quad.vert
layout(push_constant) uniform Push { mat4 mvp; } pc;
layout(location=0) in vec2 in_pos;
layout(location=1) in vec2 in_uv;
layout(location=2) in vec4 in_color;     // R8G8B8A8_UNORM delivered as normalized vec4
layout(location=0) out vec2 v_uv;
layout(location=1) out vec4 v_color;
void main() {
    gl_Position = pc.mvp * vec4(in_pos, 0.0, 1.0);
    v_uv = in_uv; v_color = in_color;
}
```
```glsl
// quad.frag
layout(binding=0) uniform sampler2D atlas;   // R8: coverage in .r
layout(location=0) in vec2 v_uv;
layout(location=1) in vec4 v_color;
layout(location=0) out vec4 frag;
void main() {
    // rects sample the reserved white texel (coverage 1) -> frag = color (D12)
    // glyphs sample their atlas rect -> coverage modulates alpha for AA
    float coverage = texture(atlas, v_uv).r;
    frag = vec4(v_color.rgb, v_color.a * coverage);
}
```

## GPU memory allocation (D17)

Two memory needs, two strategies, chosen by how often the data changes.

### Memory-type selection (D17)

```c
// Prefer DEVICE_LOCAL|HOST_VISIBLE (unified memory / ReBAR): mappable AND fast.
// Fall back to HOST_VISIBLE|HOST_COHERENT.
uint32_t find_mem_type(VkPhysicalDevice phys, uint32_t type_bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((type_bits & (1u << i)) &&
            (mp.memoryTypes[i].propertyFlags & want) == want)
            return i;
    return UINT32_MAX;
}
```

### The dynamic vertex ring (D17)

```c
VkDeviceSize slot = MAX_VISIBLE_QUADS * 6 * sizeof(Vertex);  // 6 verts/quad (D11)
// One VkDeviceMemory holding N buffers back-to-back, each at its required alignment.
for (i in 0..N) vkCreateBuffer(slot, VERTEX_BUFFER_BIT, &vbuf[i]);
VkMemoryRequirements req; vkGetBufferMemoryRequirements(device, vbuf[0], &req);
VkDeviceSize stride = align_up(req.size, req.alignment);

VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
                           | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
                           | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
uint32_t mt = find_mem_type(phys, req.memoryTypeBits, want);
if (mt == UINT32_MAX) mt = find_mem_type(phys, req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);

vkAllocateMemory(stride * N, mt, &vmem);
for (i in 0..N) {
    vkBindBufferMemory(vbuf[i], vmem, i * stride);
    vkMapMemory(vmem, i * stride, slot, 0, &mapped[i]);   // persistent map (never unmapped)
}
```

> **Write forward-only into `mapped[]`** — host-visible memory is often
> write-combined; reading back (read-modify-write) is brutally slow. `HOST_COHERENT`
> means no `vkFlushMappedMemoryRanges` is needed.

### The atlas image memory (D18)

Allocation here; the upload (staging + transitions) is owned by
[`text.md`](text.md). The atlas is **`R8_UNORM`, `DEVICE_LOCAL`**, uploaded once,
read-only thereafter — so it needs no per-frame duplication and exactly one
descriptor set.

```c
VkImageCreateInfo ici = {
    .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R8_UNORM,
    .extent = { ATLAS_W, ATLAS_H, 1 }, .mipLevels = 1, .arrayLayers = 1,
    .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
    .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
    .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
};
// device-local memory via find_mem_type(..., DEVICE_LOCAL_BIT)
```

## Public interface

```c
[[nodiscard]] int  vk_pipeline_init(VkPipeline *p, VkContext *c);
void               vk_pipeline_destroy(VkPipeline *p, VkContext *c);
// renderer2d.c uses: p->mapped[f], p->vbuf[f], p->pipeline, p->pipeline_layout, p->atlas_set
```

## Footprint check

```
vertex ring:  65536 quads × 6 × 20 B × 2 frames ≈ 15 MB worst case (4K screen)
atlas:        1024 × 512 × R8                    ≈  0.5 MB
```

The vertex ring dominates here only because v1 uses 6 verts/quad; instancing
(deferred) would cut it ~7×. The atlas is the footprint floor.
