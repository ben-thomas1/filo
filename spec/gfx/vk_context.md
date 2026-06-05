# gfx/vk_context — instance, device, swapchain, sync, frame loop

**Module:** `src/gfx/vk_context.{c,h}`
**Decisions:** D7, D15, D16, D22 (see [`spec/README.md`](../README.md))

Owns the Vulkan objects that exist for the program's lifetime (instance →
device → queue), the swapchain (recreated on resize), and the per-frame
synchronization primitives. This is the "boilerplate wall" — ~600 lines written
once and rarely touched.

## Owned state

```c
// gfx/vk_context.h
typedef struct {
    GLFWwindow      *window;
    VkInstance       instance;
    VkSurfaceKHR     surface;
    VkPhysicalDevice phys;
    VkDevice         device;
    uint32_t         queue_family;
    VkQueue          queue;            // graphics == present (one unified queue)

    VkSwapchainKHR   swapchain;
    VkFormat         swapchain_format;
    VkExtent2D       extent;
    uint32_t         image_count;
    VkImage         *images;           // owned by the swapchain (not allocated by us)
    VkImageView     *views;
    VkFramebuffer   *framebuffers;     // one per swapchain image

    // per frame-in-flight (N = MAX_FRAMES_IN_FLIGHT, D16)
    VkCommandPool    cmd_pool;
    VkCommandBuffer  cmd[MAX_FRAMES_IN_FLIGHT];
    VkSemaphore      image_available[MAX_FRAMES_IN_FLIGHT];
    VkSemaphore      render_finished[MAX_FRAMES_IN_FLIGHT];
    VkFence          in_flight[MAX_FRAMES_IN_FLIGHT];
    uint32_t         frame;            // current % N
} VkContext;
```

## Bring-up order

Each object depends on the previous; this order is mandatory.

```
glfwInit()
glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API)   ← no OpenGL context; we own rendering
glfwCreateWindow()

── instance ────────────────────────────────────────────────
exts  = glfwGetRequiredInstanceExtensions(&n)
exts += platform_vk_instance_extensions(&m)    ← VK_KHR_portability_enumeration (macOS)
flags = platform_vk_instance_flags()           ← ENUMERATE_PORTABILITY_BIT_KHR (macOS) / 0
layers = debug ? {"VK_LAYER_KHRONOS_validation"} : {}
vkCreateInstance

── surface ─────────────────────────────────────────────────
glfwCreateWindowSurface(instance, window)      ← GLFW hides the per-OS WSI call

── physical device ─────────────────────────────────────────
vkEnumeratePhysicalDevices → pick first with:
    a queue family with VK_QUEUE_GRAPHICS_BIT, AND
    vkGetPhysicalDeviceSurfaceSupportKHR == true on that family
  (MoltenVK: one device, one unified family — trivial)

── logical device + queue ──────────────────────────────────
dev_exts = {VK_KHR_swapchain} + platform_vk_device_extensions()  ← portability_subset (macOS)
vkCreateDevice ; vkGetDeviceQueue → queue

── swapchain (see create_swapchain below) ──────────────────
── command pool + buffers, sync objects (see below) ────────
```

## Swapchain creation / recreation (D15, D22)

Factored into `create_swapchain()` so resize can call it again.

```c
void create_swapchain(VkContext *c) {
    VkSurfaceCapabilitiesKHR caps;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(c->phys, c->surface, &caps);

    c->extent = clamp_to(caps, glfw_framebuffer_size(c->window));
    c->swapchain_format = choose_format(c);        // prefer B8G8R8A8 (sRGB vs UNORM: gamma)
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;   // D15: vsync, no tearing, no spin
    uint32_t want = caps.minImageCount + 1;            // (clamped to maxImageCount)

    vkCreateSwapchainKHR(...);
    vkGetSwapchainImagesKHR(...);                   // images owned by the swapchain
    for (each image) vkCreateImageView(...);
    for (each view)  vkCreateFramebuffer(view, render_pass);  // render_pass from vk_pipeline
}
```

`recreate_swapchain()` (called when acquire/present returns
`VK_ERROR_OUT_OF_DATE_KHR` or GLFW reports a resize):

```c
void recreate_swapchain(VkContext *c) {
    int w = 0, h = 0;
    glfwGetFramebufferSize(c->window, &w, &h);
    while (w == 0 || h == 0) {                      // minimized: park until restored
        glfwWaitEvents();
        glfwGetFramebufferSize(c->window, &w, &h);
    }
    vkDeviceWaitIdle(c->device);                    // can't destroy in-use objects
    destroy_framebuffers_views_swapchain(c);
    create_swapchain(c);
    // render pass + pipeline survive: viewport/scissor are dynamic (vk_pipeline.md)
    app.dirty = true;                               // force a redraw at the new size
}
```

> The render pass and pipeline are **not** rebuilt on resize because viewport and
> scissor are dynamic state. Only swapchain/views/framebuffers are recreated.

## Sync objects (D16)

`N = MAX_FRAMES_IN_FLIGHT = 2`. Their roles are distinct — internalize this:

```
image_available[i]  VkSemaphore  GPU↔GPU: swapchain image ready to render into
render_finished[i]  VkSemaphore  GPU↔GPU: render done, safe to present
in_flight[i]        VkFence      GPU→CPU: this frame's cmd buffer fully retired
```

The **semaphores** order the GPU's own acquire→render→present chain. The
**fence** is the CPU's gate: it guarantees the CPU never overwrites command
buffer / vertex buffer slot `i` while the GPU still reads it.

```c
VkFenceCreateInfo fci = { .flags = VK_FENCE_CREATE_SIGNALED_BIT };  // so frame 0 doesn't deadlock
for (i in 0..N) {
    vkCreateSemaphore(&image_available[i]);
    vkCreateSemaphore(&render_finished[i]);
    vkCreateFence(&fci, &in_flight[i]);
}
```

## The event-driven frame loop (D7)

This is the §efficiency-#1 decision. The program **sleeps** between interactions
instead of spinning a render loop. Lives in `main.c` but drives this module.

```c
while (!glfwWindowShouldClose(c->window)) {
    glfwWaitEvents();          // BLOCKS at ~0% CPU until input / resize / posted wakeup
    // input callbacks (ui/) already mutated `app` and set app.dirty if anything changed
    if (app.dirty) {
        render_frame(c);       // see below + renderer2d.md for geometry build
        app.dirty = false;
    }
}
```

No scroll / click / nav → no `render_frame`, no GPU work, no power draw.

## One frame: `render_frame` (the sync dance)

Geometry is built into the mapped vertex ring **before** recording (renderer2d.md
owns that step; shown here as `build_geometry`).

```c
void render_frame(VkContext *c) {
    uint32_t f = c->frame;                               // 0..N-1

    // (1) CPU waits its turn — slot f is safe to reuse only after the GPU retires it
    vkWaitForFences(c->device, 1, &c->in_flight[f], VK_TRUE, UINT64_MAX);

    // (2) acquire a swapchain image
    uint32_t img;
    VkResult r = vkAcquireNextImageKHR(c->device, c->swapchain, UINT64_MAX,
                                       c->image_available[f], VK_NULL_HANDLE, &img);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) { recreate_swapchain(c); return; }

    vkResetFences(c->device, 1, &c->in_flight[f]);       // only reset once we WILL submit

    // (3) build this frame's quads into the mapped vertex ring (renderer2d.md)
    uint32_t vertex_count = build_geometry(f);

    // (4) record
    vkResetCommandBuffer(c->cmd[f], 0);
    record_commands(c, f, img, vertex_count);            // render pass + 1 draw (renderer2d.md)

    // (5) submit
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = {
        .waitSemaphoreCount = 1, .pWaitSemaphores = &c->image_available[f],
        .pWaitDstStageMask  = &wait_stage,
        .commandBufferCount = 1, .pCommandBuffers = &c->cmd[f],
        .signalSemaphoreCount = 1, .pSignalSemaphores = &c->render_finished[f],
    };
    vkQueueSubmit(c->queue, 1, &si, c->in_flight[f]);    // fence signaled when GPU done

    // (6) present
    VkPresentInfoKHR pi = {
        .waitSemaphoreCount = 1, .pWaitSemaphores = &c->render_finished[f],
        .swapchainCount = 1, .pSwapchains = &c->swapchain, .pImageIndices = &img,
    };
    r = vkQueuePresentKHR(c->queue, &pi);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) recreate_swapchain(c);

    c->frame = (f + 1) % MAX_FRAMES_IN_FLIGHT;
}
```

Dependency chain: acquire signals `image_available` → submit waits on it before
the color-attachment-output stage, signals `render_finished` → present waits on
`render_finished`. The fence (step 1) is orthogonal CPU↔GPU flow control.

## Shutdown (reverse order)

```c
vkDeviceWaitIdle(c->device);          // let all in-flight frames retire
// sync objects → command pool → framebuffers → views → swapchain
// (pipeline / render pass / descriptors / atlas / vertex ring: see vk_pipeline.md)
// device → surface → instance
glfwDestroyWindow(c->window); glfwTerminate();
```

## Public interface

```c
[[nodiscard]] int  vk_context_init(VkContext *c, int w, int h, const char *title);
void               vk_context_destroy(VkContext *c);
void               recreate_swapchain(VkContext *c);
void               render_frame(VkContext *c);
```
