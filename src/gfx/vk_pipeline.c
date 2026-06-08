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

    if (create_vertex_ring(p, c) != 0 ||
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
        .white_u = 0.0f,
        .white_v = 0.0f,
        .atlas_w = 1.0f,
        .atlas_h = 1.0f,
    };
    r2d_begin(&b, frame);
    return b;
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
    if (p->vmem) {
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
