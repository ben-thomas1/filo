#ifndef FILO_GFX_VK_PIPELINE_H
#define FILO_GFX_VK_PIPELINE_H

#include "gfx/renderer2d.h"
#include "gfx/text.h"
#include "gfx/vk_context.h"

typedef struct {
    float mvp[16];
} PushConstants;

static_assert(sizeof(PushConstants) <= 128, "exceeds common maxPushConstantsSize");

typedef struct VkPipeline2D {
    uint64_t preview_version;
    VkDescriptorSetLayout set_layout;
    VkPipelineLayout pipeline_layout;
    VkPipeline pipeline;
    VkDescriptorPool desc_pool;
    VkDescriptorSet atlas_set;
    VkSampler sampler;
    VkImage atlas;
    VkImageView atlas_view;
    VkDeviceMemory atlas_mem;
    VkBuffer vbuf[MAX_FRAMES_IN_FLIGHT];
    VkDeviceMemory vmem;
    void *mapped[MAX_FRAMES_IN_FLIGHT];
    VkDeviceSize slot_size;
    VkDeviceSize stride;
    float white_u;
    float white_v;
} VkPipeline2D;

[[nodiscard]] int vk_pipeline_init(VkPipeline2D *p, VkContext *c);
[[nodiscard]] int vk_pipeline_upload_font(VkPipeline2D *p, VkContext *c, const Font *font);
[[nodiscard]] int vk_pipeline_upload_preview(VkPipeline2D *p, VkContext *c, const FilePreview *preview);
void vk_pipeline_destroy(VkPipeline2D *p, VkContext *c);
Batch vk_pipeline_begin_batch(VkPipeline2D *p, uint32_t frame);

#endif
