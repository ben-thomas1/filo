#ifndef FILO_GFX_VK_PIPELINE_H
#define FILO_GFX_VK_PIPELINE_H

#include "gfx/renderer2d.h"
#include "gfx/vk_context.h"

typedef struct {
    float mvp[16];
} PushConstants;

static_assert(sizeof(PushConstants) <= 128, "exceeds common maxPushConstantsSize");

typedef struct VkPipeline2D {
    VkPipelineLayout pipeline_layout;
    VkPipeline pipeline;
    VkBuffer vbuf[MAX_FRAMES_IN_FLIGHT];
    VkDeviceMemory vmem;
    void *mapped[MAX_FRAMES_IN_FLIGHT];
    VkDeviceSize slot_size;
    VkDeviceSize stride;
} VkPipeline2D;

[[nodiscard]] int vk_pipeline_init(VkPipeline2D *p, VkContext *c);
void vk_pipeline_destroy(VkPipeline2D *p, VkContext *c);
Batch vk_pipeline_begin_batch(VkPipeline2D *p, uint32_t frame);

#endif
