#include "config.h"
#include "gfx/text.h"
#include "gfx/vk_context.h"
#include "gfx/vk_pipeline.h"
#include "memory.h"
#include "ui/app.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : ".";
    Arena arena = arena_create(PER_DIR_BYTES);

    if (app_init(&app, &arena, path) != 0) {
        fprintf(stderr, "filo: cannot list '%s': %s\n", path, strerror(errno));
        arena_destroy(&arena);
        return 1;
    }

    VkContext vk;
    if (vk_context_init(&vk, 1024, 768, "filo") != 0) {
        fprintf(stderr, "filo: cannot initialize Vulkan window: %s\n", strerror(errno));
        arena_destroy(&arena);
        return 1;
    }

    Font font;
    if (font_build(&font, 26.0f) != 0) {
        fprintf(stderr, "filo: cannot build font atlas: %s\n", strerror(errno));
        vk_context_destroy(&vk);
        arena_destroy(&arena);
        return 1;
    }

    VkPipeline2D pipeline;
    if (vk_pipeline_init(&pipeline, &vk) != 0) {
        fprintf(stderr, "filo: cannot initialize Vulkan pipeline: %s\n", strerror(errno));
        vk_context_destroy(&vk);
        arena_destroy(&arena);
        return 1;
    }
    if (vk_pipeline_upload_font(&pipeline, &vk, &font) != 0) {
        fprintf(stderr, "filo: cannot upload font atlas: %s\n", strerror(errno));
        vk_pipeline_destroy(&pipeline, &vk);
        vk_context_destroy(&vk);
        arena_destroy(&arena);
        return 1;
    }
    vk_context_set_pipeline(&vk, &pipeline);
    vk_context_set_font(&vk, &font);

    app.dirty = true;
    bool prev_scanning = false;
    while (!glfwWindowShouldClose(vk.window)) {
        bool scanning = app_props_scanning(&app);
        if (app.dirty || scanning || prev_scanning) {
            render_frame(&vk);
            app.dirty = false;
        }
        prev_scanning = scanning;

        if (scanning) {
            glfwWaitEventsTimeout(0.05);
        } else {
            glfwWaitEvents();
        }
    }

    vk_pipeline_destroy(&pipeline, &vk);
    vk_context_destroy(&vk);
    arena_destroy(&arena);
    return 0;
}
