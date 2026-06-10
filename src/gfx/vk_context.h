#ifndef FILO_GFX_VK_CONTEXT_H
#define FILO_GFX_VK_CONTEXT_H

#include "config.h"
#include "ui/app.h"

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

typedef struct Font Font;
typedef struct VkPipeline2D VkPipeline2D;

typedef struct {
    GLFWwindow *window;
    VkInstance instance;
    VkSurfaceKHR surface;
    VkPhysicalDevice phys;
    VkDevice device;
    uint32_t queue_family;
    VkQueue queue;

    VkSwapchainKHR swapchain;
    VkFormat swapchain_format;
    VkExtent2D extent;
    uint32_t image_count;
    VkImage images[MAX_SWAPCHAIN_IMAGES];
    VkImageView views[MAX_SWAPCHAIN_IMAGES];
    VkRenderPass render_pass;
    VkFramebuffer framebuffers[MAX_SWAPCHAIN_IMAGES];

    VkCommandPool cmd_pool;
    VkCommandBuffer cmd[MAX_FRAMES_IN_FLIGHT];
    VkSemaphore image_available[MAX_FRAMES_IN_FLIGHT];
    VkSemaphore render_finished[MAX_FRAMES_IN_FLIGHT];
    VkFence in_flight[MAX_FRAMES_IN_FLIGHT];
    uint32_t frame;
    bool framebuffer_resized;
    VkPipeline2D *pipeline;
    const Font *font;
} VkContext;

[[nodiscard]] int vk_context_init(VkContext *c, int w, int h, const char *title);
void vk_context_set_pipeline(VkContext *c, VkPipeline2D *pipeline);
void vk_context_set_font(VkContext *c, const Font *font);
void vk_context_destroy(VkContext *c);
void recreate_swapchain(VkContext *c);
void render_frame(VkContext *c);
void watch_poll(App *app);
void watch_shutdown(void);

#endif
