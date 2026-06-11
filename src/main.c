#include "config.h"
#include "gfx/text.h"
#include "gfx/vk_context.h"
#include "gfx/vk_pipeline.h"
#include "memory.h"
#include "ui/app.h"
#include "ui/favourites.h"
#include "ui/tree.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    const char *home = getenv("HOME");
    bool have_home = home && home[0] != '\0';
    const char *path = argc > 1 ? argv[1] : (have_home ? home : ".");
    Arena arena = arena_create(PER_DIR_BYTES);

    if (app_init(&app, &arena, path) != 0) {
        fprintf(stderr, "filo: cannot list '%s': %s\n", path, strerror(errno));
        arena_destroy(&arena);
        return 1;
    }

    tree_init(&tree, "/");
    if (have_home) {
        tree_reveal(&tree, home, app.show_hidden);
    }
    favourites_load(&favourites);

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
    bool prev_busy = false;
    while (!glfwWindowShouldClose(vk.window)) {
        watch_poll(&app);
        bool busy = app_props_scanning(&app) || app_paste_active(&app);
        if (app.dirty || busy || prev_busy) {
            render_frame(&vk);
            app.dirty = false;
        }
        prev_busy = busy;

        if (busy) {
            glfwWaitEventsTimeout(0.05);
        } else {
            glfwWaitEvents();
        }
    }

    watch_shutdown();
    tree_free(&tree);
    vk_pipeline_destroy(&pipeline, &vk);
    vk_context_destroy(&vk);
    arena_destroy(&arena);
    return 0;
}
