#include "gfx/vk_pipeline.h"

#include <errno.h>
#include <stdalign.h>
#include <stdio.h>
#include <string.h>

alignas(4) static const unsigned char quad_vert_spv[] = {
#embed "quad.vert.spv"
};

alignas(4) static const unsigned char quad_frag_spv[] = {
#embed "quad.frag.spv"
};

static_assert(sizeof quad_vert_spv % 4 == 0, "SPIR-V must be word-sized");
static_assert(sizeof quad_frag_spv % 4 == 0, "SPIR-V must be word-sized");

static bool vk_ok(VkResult r, const char *what) {
    if (r == VK_SUCCESS) {
        return true;
    }
    fprintf(stderr, "filo: %s failed: VkResult %d\n", what, r);
    errno = EIO;
    return false;
}

static VkDeviceSize align_up(VkDeviceSize n, VkDeviceSize align) {
    return (n + align - 1) & ~(align - 1);
}

static uint32_t find_mem_type(VkPhysicalDevice phys, uint32_t type_bits,
                              VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        if ((type_bits & (1u << i)) &&
            (mp.memoryTypes[i].propertyFlags & want) == want) {
            return i;
        }
    }
    return UINT32_MAX;
}

static int create_shader_module(VkDevice device, const unsigned char *bytes, size_t n,
                                VkShaderModule *out) {
    VkShaderModuleCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = n,
        .pCode = (const uint32_t *)bytes,
    };
    return vk_ok(vkCreateShaderModule(device, &ci, NULL, out),
                 "vkCreateShaderModule") ? 0 : -1;
}

static int create_vertex_ring(VkPipeline2D *p, VkContext *c) {
    p->slot_size = MAX_VISIBLE_QUADS * 6u * sizeof(Vertex);

    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        VkBufferCreateInfo bci = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = p->slot_size,
            .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        };
        if (!vk_ok(vkCreateBuffer(c->device, &bci, NULL, &p->vbuf[i]),
                   "vkCreateBuffer")) {
            return -1;
        }
    }

    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(c->device, p->vbuf[0], &req);
    p->stride = align_up(req.size, req.alignment);

    VkMemoryPropertyFlags fast = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT |
                                 VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                 VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint32_t mt = find_mem_type(c->phys, req.memoryTypeBits, fast);
    if (mt == UINT32_MAX) {
        mt = find_mem_type(c->phys, req.memoryTypeBits,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                           VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    }
    if (mt == UINT32_MAX) {
        fprintf(stderr, "filo: no host-visible memory type for vertex ring\n");
        errno = ENODEV;
        return -1;
    }

    VkMemoryAllocateInfo mai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = p->stride * MAX_FRAMES_IN_FLIGHT,
        .memoryTypeIndex = mt,
    };
    if (!vk_ok(vkAllocateMemory(c->device, &mai, NULL, &p->vmem),
               "vkAllocateMemory")) {
        return -1;
    }

    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        VkDeviceSize off = p->stride * i;
        if (!vk_ok(vkBindBufferMemory(c->device, p->vbuf[i], p->vmem, off),
                   "vkBindBufferMemory")) {
            return -1;
        }
    }

    void *base = NULL;
    if (!vk_ok(vkMapMemory(c->device, p->vmem, 0, p->stride * MAX_FRAMES_IN_FLIGHT,
                           0, &base),
               "vkMapMemory")) {
        return -1;
    }
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        p->mapped[i] = (unsigned char *)base + p->stride * i;
    }
    return 0;
}

static int create_buffer(VkContext *c, VkDeviceSize size, VkBufferUsageFlags usage,
                         VkMemoryPropertyFlags props, VkBuffer *buf, VkDeviceMemory *mem) {
    VkBufferCreateInfo bci = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size,
        .usage = usage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    if (!vk_ok(vkCreateBuffer(c->device, &bci, NULL, buf), "vkCreateBuffer")) {
        return -1;
    }

    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(c->device, *buf, &req);
    uint32_t mt = find_mem_type(c->phys, req.memoryTypeBits, props);
    if (mt == UINT32_MAX) {
        errno = ENODEV;
        return -1;
    }

    VkMemoryAllocateInfo mai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = req.size,
        .memoryTypeIndex = mt,
    };
    if (!vk_ok(vkAllocateMemory(c->device, &mai, NULL, mem), "vkAllocateMemory") ||
        !vk_ok(vkBindBufferMemory(c->device, *buf, *mem, 0), "vkBindBufferMemory")) {
        return -1;
    }
    return 0;
}

static int create_atlas_resources(VkPipeline2D *p, VkContext *c) {
    VkDescriptorSetLayoutBinding b0 = {
        .binding = 0,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .descriptorCount = 1,
        .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
    };
    VkDescriptorSetLayoutCreateInfo slci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1,
        .pBindings = &b0,
    };
    if (!vk_ok(vkCreateDescriptorSetLayout(c->device, &slci, NULL, &p->set_layout),
               "vkCreateDescriptorSetLayout")) {
        return -1;
    }

    VkImageCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = { ATLAS_W, ATLAS_H, 1 },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    if (!vk_ok(vkCreateImage(c->device, &ici, NULL, &p->atlas), "vkCreateImage")) {
        return -1;
    }

    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(c->device, p->atlas, &req);
    uint32_t mt = find_mem_type(c->phys, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mt == UINT32_MAX) {
        errno = ENODEV;
        return -1;
    }
    VkMemoryAllocateInfo mai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = req.size,
        .memoryTypeIndex = mt,
    };
    if (!vk_ok(vkAllocateMemory(c->device, &mai, NULL, &p->atlas_mem),
               "vkAllocateMemory") ||
        !vk_ok(vkBindImageMemory(c->device, p->atlas, p->atlas_mem, 0),
               "vkBindImageMemory")) {
        return -1;
    }

    VkImageViewCreateInfo vci = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = p->atlas,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
    };
    if (!vk_ok(vkCreateImageView(c->device, &vci, NULL, &p->atlas_view),
               "vkCreateImageView")) {
        return -1;
    }

    VkSamplerCreateInfo sci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .maxLod = 0.0f,
    };
    if (!vk_ok(vkCreateSampler(c->device, &sci, NULL, &p->sampler),
               "vkCreateSampler")) {
        return -1;
    }

    VkDescriptorPoolSize pool_size = {
        .type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .descriptorCount = 1,
    };
    VkDescriptorPoolCreateInfo dpci = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets = 1,
        .poolSizeCount = 1,
        .pPoolSizes = &pool_size,
    };
    if (!vk_ok(vkCreateDescriptorPool(c->device, &dpci, NULL, &p->desc_pool),
               "vkCreateDescriptorPool")) {
        return -1;
    }

    VkDescriptorSetAllocateInfo dsai = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = p->desc_pool,
        .descriptorSetCount = 1,
        .pSetLayouts = &p->set_layout,
    };
    if (!vk_ok(vkAllocateDescriptorSets(c->device, &dsai, &p->atlas_set),
               "vkAllocateDescriptorSets")) {
        return -1;
    }

    return 0;
}

static int create_graphics_pipeline(VkPipeline2D *p, VkContext *c) {
    VkShaderModule vert = VK_NULL_HANDLE;
    VkShaderModule frag = VK_NULL_HANDLE;
    if (create_shader_module(c->device, quad_vert_spv, sizeof quad_vert_spv, &vert) != 0 ||
        create_shader_module(c->device, quad_frag_spv, sizeof quad_frag_spv, &frag) != 0) {
        if (vert) {
            vkDestroyShaderModule(c->device, vert, NULL);
        }
        return -1;
    }

    VkPipelineShaderStageCreateInfo stages[] = {
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_VERTEX_BIT,
            .module = vert,
            .pName = "main",
        },
        {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = frag,
            .pName = "main",
        },
    };

    VkVertexInputBindingDescription binding = {
        .binding = 0,
        .stride = sizeof(Vertex),
        .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
    };
    VkVertexInputAttributeDescription attrs[] = {
        {
            .location = 0,
            .binding = 0,
            .format = VK_FORMAT_R32G32_SFLOAT,
            .offset = offsetof(Vertex, pos),
        },
        {
            .location = 1,
            .binding = 0,
            .format = VK_FORMAT_R32G32_SFLOAT,
            .offset = offsetof(Vertex, uv),
        },
        {
            .location = 2,
            .binding = 0,
            .format = VK_FORMAT_R8G8B8A8_UNORM,
            .offset = offsetof(Vertex, color),
        },
    };
    VkPipelineVertexInputStateCreateInfo vi = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &binding,
        .vertexAttributeDescriptionCount = sizeof attrs / sizeof attrs[0],
        .pVertexAttributeDescriptions = attrs,
    };
    VkPipelineInputAssemblyStateCreateInfo ia = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    };
    VkPipelineViewportStateCreateInfo vp = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount = 1,
    };
    VkPipelineRasterizationStateCreateInfo rs = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_NONE,
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
        .lineWidth = 1.0f,
    };
    VkPipelineMultisampleStateCreateInfo ms = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
    };
    VkPipelineColorBlendAttachmentState blend_att = {
        .blendEnable = VK_TRUE,
        .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaBlendOp = VK_BLEND_OP_ADD,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
    };
    VkPipelineColorBlendStateCreateInfo blend = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &blend_att,
    };
    VkDynamicState dyns[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dyn = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = sizeof dyns / sizeof dyns[0],
        .pDynamicStates = dyns,
    };
    VkPushConstantRange pc = {
        .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
        .offset = 0,
        .size = sizeof(PushConstants),
    };
    VkPipelineLayoutCreateInfo lci = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1,
        .pSetLayouts = &p->set_layout,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &pc,
    };
    if (!vk_ok(vkCreatePipelineLayout(c->device, &lci, NULL, &p->pipeline_layout),
               "vkCreatePipelineLayout")) {
        vkDestroyShaderModule(c->device, frag, NULL);
        vkDestroyShaderModule(c->device, vert, NULL);
        return -1;
    }

    VkGraphicsPipelineCreateInfo pci = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2,
        .pStages = stages,
        .pVertexInputState = &vi,
        .pInputAssemblyState = &ia,
        .pViewportState = &vp,
        .pRasterizationState = &rs,
        .pMultisampleState = &ms,
        .pColorBlendState = &blend,
        .pDynamicState = &dyn,
        .layout = p->pipeline_layout,
        .renderPass = c->render_pass,
        .subpass = 0,
    };
    int rc = vk_ok(vkCreateGraphicsPipelines(c->device, VK_NULL_HANDLE, 1, &pci,
                                             NULL, &p->pipeline),
                   "vkCreateGraphicsPipelines") ? 0 : -1;

    vkDestroyShaderModule(c->device, frag, NULL);
    vkDestroyShaderModule(c->device, vert, NULL);
    return rc;
}

int vk_pipeline_init(VkPipeline2D *p, VkContext *c) {
    if (!p || !c) {
        errno = EINVAL;
        return -1;
    }
    *p = (VkPipeline2D){};

    if (create_atlas_resources(p, c) != 0 ||
        create_vertex_ring(p, c) != 0 ||
        create_graphics_pipeline(p, c) != 0) {
        vk_pipeline_destroy(p, c);
        return -1;
    }
    return 0;
}

Batch vk_pipeline_begin_batch(VkPipeline2D *p, uint32_t frame) {
    Batch b = {
        .out = p->mapped[frame],
        .cap = MAX_VISIBLE_QUADS * 6u,
        .white_u = p->white_u,
        .white_v = p->white_v,
        .atlas_w = 1.0f,
        .atlas_h = 1.0f,
    };
    r2d_begin(&b, frame);
    return b;
}

static VkCommandBuffer begin_one_shot(VkContext *c) {
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo ai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = c->cmd_pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    if (vkAllocateCommandBuffers(c->device, &ai, &cmd) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }

    VkCommandBufferBeginInfo bi = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    if (vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS) {
        vkFreeCommandBuffers(c->device, c->cmd_pool, 1, &cmd);
        return VK_NULL_HANDLE;
    }
    return cmd;
}

static int end_one_shot(VkContext *c, VkCommandBuffer cmd) {
    if (!vk_ok(vkEndCommandBuffer(cmd), "vkEndCommandBuffer")) {
        vkFreeCommandBuffers(c->device, c->cmd_pool, 1, &cmd);
        return -1;
    }

    VkSubmitInfo si = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &cmd,
    };
    int rc = vk_ok(vkQueueSubmit(c->queue, 1, &si, VK_NULL_HANDLE), "vkQueueSubmit") &&
             vk_ok(vkQueueWaitIdle(c->queue), "vkQueueWaitIdle") ? 0 : -1;
    vkFreeCommandBuffers(c->device, c->cmd_pool, 1, &cmd);
    return rc;
}

static void transition_atlas(VkCommandBuffer cmd, VkImage image,
                             VkImageLayout old_layout, VkImageLayout new_layout) {
    VkImageMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .oldLayout = old_layout,
        .newLayout = new_layout,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
    };

    VkPipelineStageFlags src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    VkPipelineStageFlags dst_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    if (old_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        src_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
    }
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    if (new_layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        src_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        dst_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    }

    vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static int upload_atlas(VkPipeline2D *p, VkContext *c, const uint8_t *pixels,
                        uint32_t w, uint32_t h, bool font) {
    VkDeviceSize bytes = (VkDeviceSize)w*h*4;
    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory staging_mem = VK_NULL_HANDLE;
    if (create_buffer(c, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                      &staging, &staging_mem) != 0) {
        return -1;
    }

    void *mapped = NULL;
    if (!vk_ok(vkMapMemory(c->device, staging_mem, 0, bytes, 0, &mapped), "vkMapMemory")) {
        vkDestroyBuffer(c->device, staging, NULL);
        vkFreeMemory(c->device, staging_mem, NULL);
        return -1;
    }
    if (font) {
        uint32_t *dst = mapped;
        for (size_t i = 0; i < (size_t)w*h; i++) { dst[i] = rgba(255,255,255,pixels[i]); }
    } else { memcpy(mapped, pixels, bytes); }
    vkUnmapMemory(c->device, staging_mem);

    VkCommandBuffer cmd = begin_one_shot(c);
    if (!cmd) {
        vkDestroyBuffer(c->device, staging, NULL);
        vkFreeMemory(c->device, staging_mem, NULL);
        return -1;
    }

    transition_atlas(cmd, p->atlas, font ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy copy = {
        .imageSubresource = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .mipLevel = 0,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
        .imageOffset = { 0, font ? 0 : ATLAS_H - THUMB_SIZE, 0 },
        .imageExtent = { w, h, 1 },
    };
    vkCmdCopyBufferToImage(cmd, staging, p->atlas, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           1, &copy);
    transition_atlas(cmd, p->atlas, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    int rc = end_one_shot(c, cmd);
    vkDestroyBuffer(c->device, staging, NULL);
    vkFreeMemory(c->device, staging_mem, NULL);
    return rc;
}

int vk_pipeline_upload_preview(VkPipeline2D *p, VkContext *c, const FilePreview *image) {
    return upload_atlas(p,c,image->rgba,image->width,image->height,false);
}

int vk_pipeline_upload_font(VkPipeline2D *p, VkContext *c, const Font *font) {
    if (!p || !c || !font || !font->cpu ||
        upload_atlas(p,c,font->cpu,ATLAS_W,ATLAS_H,true) != 0) { return -1; }
    VkDescriptorImageInfo ii = {
        .sampler = p->sampler,
        .imageView = p->atlas_view,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    VkWriteDescriptorSet write = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = p->atlas_set,
        .dstBinding = 0,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &ii,
    };
    vkUpdateDescriptorSets(c->device, 1, &write, 0, NULL);
    p->white_u = font->white_u;
    p->white_v = font->white_v;
    return 0;
}

void vk_pipeline_destroy(VkPipeline2D *p, VkContext *c) {
    if (!p || !c || !c->device) {
        return;
    }
    if (p->pipeline) {
        vkDestroyPipeline(c->device, p->pipeline, NULL);
    }
    if (p->pipeline_layout) {
        vkDestroyPipelineLayout(c->device, p->pipeline_layout, NULL);
    }
    if (p->desc_pool) {
        vkDestroyDescriptorPool(c->device, p->desc_pool, NULL);
    }
    if (p->sampler) {
        vkDestroySampler(c->device, p->sampler, NULL);
    }
    if (p->atlas_view) {
        vkDestroyImageView(c->device, p->atlas_view, NULL);
    }
    if (p->atlas) {
        vkDestroyImage(c->device, p->atlas, NULL);
    }
    if (p->atlas_mem) {
        vkFreeMemory(c->device, p->atlas_mem, NULL);
    }
    if (p->set_layout) {
        vkDestroyDescriptorSetLayout(c->device, p->set_layout, NULL);
    }
    if (p->vmem && p->mapped[0]) {
        vkUnmapMemory(c->device, p->vmem);
    }
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        if (p->vbuf[i]) {
            vkDestroyBuffer(c->device, p->vbuf[i], NULL);
        }
    }
    if (p->vmem) {
        vkFreeMemory(c->device, p->vmem, NULL);
    }
    *p = (VkPipeline2D){};
}
