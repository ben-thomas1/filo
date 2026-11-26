#include "gfx/vk_context.h"

#include "fs/path.h"
#include "gfx/vk_pipeline.h"
#include "platform/platform.h"
#include "ui/app.h"
#include "ui/favourites.h"
#include "ui/listview.h"
#include "ui/overlay.h"
#include "ui/tree.h"

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static void framebuffer_size_cb(GLFWwindow *window, int width, int height) {
    (void)width;
    (void)height;
    VkContext *c = glfwGetWindowUserPointer(window);
    if (c) {
        c->framebuffer_resized = true;
        app.dirty = true;
    }
}

static void apply_list_layout(VkContext *c) {
    if (!c) {
        return;
    }
    float width = (float)c->extent.width;
    float dock_w = app.preview.open ? fminf(960, width * 0.46f) :
                   app.props.open ? fminf(600, width * 0.38f) : 0;
    float side_h = c->extent.height > 188 ? (float)c->extent.height - 188.0f : 0.0f;
    float right = width - dock_w;
    float mid = (TREE_W + right) * 0.5f;
    float left = app.other && app.focus_right ? mid : TREE_W;
    listview_set_layout((ListLayout){
        .row_h = 40.0f,
        .x0 = left,
        .right = app.other && !app.focus_right ? mid : right,
        .x_name = left + 22.0f,
        .x_size = TREE_W + 760.0f,
        .x_date = TREE_W + 930.0f,
        .top = 148.0f,
        .viewport_w = (float)c->extent.width,
        .dock_w = dock_w,
        .preview_h = app.preview.open ? (app.props.open ? side_h * 0.5f : side_h) : 0,
        .viewport_h = side_h,
    });

    float side_top = 148.0f;
    float fav_h = FAV_HEADER_H + (float)favourites.n * FAV_ROW_H;
    float max_fav = side_h * 0.6f;
    if (fav_h > max_fav) {
        fav_h = max_fav;
    }
    favourites_set_band(side_top, fav_h);
    tree_set_viewport(side_top + fav_h, side_h - fav_h);
}

static void cursor_pos_framebuffer(GLFWwindow *window, double *x, double *y) {
    double wx = 0.0;
    double wy = 0.0;
    int ww = 1;
    int wh = 1;
    int fbw = 1;
    int fbh = 1;

    glfwGetCursorPos(window, &wx, &wy);
    glfwGetWindowSize(window, &ww, &wh);
    glfwGetFramebufferSize(window, &fbw, &fbh);

    *x = wx * (double)fbw / (double)ww;
    *y = wy * (double)fbh / (double)wh;
}

static void key_cb(GLFWwindow *window, int key, int scancode, int action, int mods) {
    (void)scancode;
    if (action != GLFW_PRESS && action != GLFW_REPEAT) {
        return;
    }

    VkContext *c = glfwGetWindowUserPointer(window);
    apply_list_layout(c);

    if (key == GLFW_KEY_ESCAPE && app_paste_active(&app)) {
        app_cancel_transfer(&app);
        return;
    }
    if (overlay_active(&app)) {
        if (key == GLFW_KEY_ESCAPE) {
            overlay_close(&app);
        } else if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
            overlay_confirm(&app);
        }
        return;
    }

    if (app.typing) {
        if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) {
            app_cancel_typed(&app);
        } else if ((key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) &&
                   action == GLFW_PRESS) {
            app_go_typed(&app);
        } else if (key == GLFW_KEY_BACKSPACE) {
            app_typed_backspace(&app);
        } else if (key == GLFW_KEY_DELETE) {
            app_typed_delete(&app);
        } else if (key == GLFW_KEY_LEFT) {
            app_typed_move(&app, -1);
        } else if (key == GLFW_KEY_RIGHT) {
            app_typed_move(&app, 1);
        } else if (key == GLFW_KEY_HOME) {
            app_typed_home(&app);
        } else if (key == GLFW_KEY_END) {
            app_typed_end(&app);
        }
        return;
    }

    if ((mods & GLFW_MOD_CONTROL) && (mods & GLFW_MOD_SHIFT) && key == GLFW_KEY_F) {
        app_begin_search(&app);
    } else if (key == GLFW_KEY_F6 && action == GLFW_PRESS) {
        app_toggle_split(&app);
    } else if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_T && action == GLFW_PRESS) {
        app_new_tab(&app);
    } else if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_W && action == GLFW_PRESS) {
        app_close_tab(&app);
    } else if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_TAB) {
        size_t i = 0;
        while (app.tabs[i] != app.view) { i++; }
        size_t step = (mods & GLFW_MOD_SHIFT) ? app.n_tabs - 1 : 1;
        app_select_tab(&app, (i + step) % app.n_tabs);
    } else if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_F) {
        app_filter_begin(&app);
    } else if (app.view->filtering && key == GLFW_KEY_ESCAPE) {
        app_filter_clear(&app);
    } else if (app.view->filtering && key == GLFW_KEY_BACKSPACE) {
        app_filter_backspace(&app);
    } else if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_C) {
        app_clipboard_set(&app, CLIP_COPY);
    } else if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_X) {
        app_clipboard_set(&app, CLIP_CUT);
    } else if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_V) {
        app_paste(&app);
    } else if ((mods & GLFW_MOD_CONTROL) && key == GLFW_KEY_Z) {
        app_undo(&app);
    } else if (key == GLFW_KEY_ESCAPE) {
        if (app.preview.open) {
            app_close_preview(&app);
        } else if (app.props.open) {
            app_close_properties(&app);
        } else {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
    } else if ((mods & GLFW_MOD_ALT) && key == GLFW_KEY_LEFT) {
        app_back(&app);
    } else if ((mods & GLFW_MOD_ALT) && key == GLFW_KEY_RIGHT) {
        app_forward(&app);
    } else if (key == GLFW_KEY_UP) {
        listview_move_cursor(&app, -1);
    } else if (key == GLFW_KEY_DOWN) {
        listview_move_cursor(&app, 1);
    } else if (key == GLFW_KEY_PAGE_UP) {
        listview_page(&app, -1);
    } else if (key == GLFW_KEY_PAGE_DOWN) {
        listview_page(&app, 1);
    } else if (key == GLFW_KEY_HOME) {
        if (mods & GLFW_MOD_CONTROL) {
            app_home(&app);
        } else {
            listview_move_cursor(&app, -((ptrdiff_t)app.view->n_entries));
        }
    } else if (key == GLFW_KEY_END) {
        listview_move_cursor(&app, (ptrdiff_t)app.view->n_entries);
    } else if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
        if (app.view->cursor >= 0) {
            listview_activate(&app, (size_t)app.view->cursor);
        }
    } else if (key == GLFW_KEY_BACKSPACE) {
        app_go_up(&app);
    } else if (key == GLFW_KEY_H) {
        app_toggle_hidden(&app);
    } else if (key == GLFW_KEY_1) {
        app_set_sort(&app, SORT_NAME);
    } else if (key == GLFW_KEY_2) {
        app_set_sort(&app, SORT_SIZE);
    } else if (key == GLFW_KEY_3) {
        app_set_sort(&app, SORT_DATE);
    }
}

static void char_cb(GLFWwindow *window, unsigned int codepoint) {
    (void)window;
    if (app.view->filtering && !app.typing) {
        app_filter_char(&app, codepoint);
        return;
    }
    if (!app.typing) {
        if (codepoint == '/') {
            app_begin_typed(&app, "/");
        } else if (codepoint == ':') {
            app_begin_typed(&app, "");
        }
        return;
    }

    app_typed_codepoint(&app, codepoint);
}

static void scroll_cb(GLFWwindow *window, double xoffset, double yoffset) {
    VkContext *c = glfwGetWindowUserPointer(window);
    apply_list_layout(c);

    double mx = 0.0;
    double my = 0.0;
    cursor_pos_framebuffer(window, &mx, &my);
    if (app.input_mode == INPUT_SEARCH) {
        size_t count = search_count(app.search);
        ptrdiff_t row = (ptrdiff_t)app.search_first - (ptrdiff_t)(yoffset*3);
        app.search_first = row < 0 || !count ? 0 : (size_t)row >= count ? count-1 : (size_t)row;
        app.dirty = true;
        return;
    }
    if (app.input_mode == INPUT_BATCH) {
        ptrdiff_t row = (ptrdiff_t)app.batch_first - (ptrdiff_t)(yoffset * 3);
        app.batch_first = row < 0 ? 0 : (size_t)row >= app.batch.n ? app.batch.n - 1 : (size_t)row;
        app.dirty = true;
        return;
    }
    bool shift_wheel = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
                       glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
    double dx = (xoffset + (shift_wheel ? yoffset : 0)) * 72.0;
    if (overlay_active(&app) || overlay_scroll(&app, mx, my, dx, shift_wheel ? 0 : yoffset * 72.0)) {
        return;
    }
    ListLayout lay = listview_layout();
    if (mx < TREE_W && my >= lay.top && my < lay.top + lay.viewport_h) {
        bool shift = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS ||
                     glfwGetKey(window, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
        if (shift) {
            tree_scroll_x(&tree, yoffset * 72.0);
        } else {
            tree_scroll(&tree, yoffset * 72.0);
            if (xoffset != 0.0) {
                tree_scroll_x(&tree, xoffset * 72.0);
            }
        }
        app.dirty = true;
        return;
    }

    listview_scroll(&app, yoffset * 72.0);
}

static void drop_at(double mx, double my) {
    if (overlay_dock_hit(mx, my)) {
        return;
    }
    char dest[PATH_MAX];
    ptrdiff_t over = listview_hit(&app, mx, my);
    if (favourites_band_contains(mx, my)) {
        app_add_drag_to_favourites(&app);
    } else if (tree_target_path(&tree, mx, my, dest)) {
        app_drop_move(&app, dest);
    } else if (over >= 0 && view_entry(app.view, over)->type == ENTRY_DIR) {
        path_join(dest, app.view->cwd, view_entry(app.view, over)->name);
        app_drop_move(&app, dest);
    } else if (listview_button_hit(&app, mx, my) == LIST_BUTTON_UP) {
        path_parent(dest, app.view->cwd);
        app_drop_move(&app, dest);
    }
}

static void mouse_button_cb(GLFWwindow *window, int button, int action, int mods) {
    if (button != GLFW_MOUSE_BUTTON_LEFT && button != GLFW_MOUSE_BUTTON_RIGHT) {
        return;
    }

    VkContext *c = glfwGetWindowUserPointer(window);
    apply_list_layout(c);

    double mx = 0.0;
    double my = 0.0;
    cursor_pos_framebuffer(window, &mx, &my);

    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE) {
        if (app.drag.active) {
            drop_at(mx, my);
        } else if (app.drag.pending && app.drag.from_tree) {
            tree_toggle_path(&tree, app.drag.origin_path, app.view->show_hidden);
        } else if (app.drag.pending && app.drag.collapse_on_release) {
            listview_click(&app, app.drag.press_x, app.drag.press_y, false, false);
        }
        app.drag.active = false;
        app.drag.pending = false;
        app.drag.collapse_on_release = false;
        app.drag.from_tree = false;
        app.dirty = true;
        return;
    }

    if (app.input_mode == INPUT_SEARCH) {
        ListLayout lay = listview_layout();
        if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS &&
            my >= 108 && 108 + (floor((my-108)/32)+1)*32 <= lay.top+lay.viewport_h) {
            app_reveal_match(&app,app.search_first+(size_t)((my-108)/32));
        }
        return;
    }
    if (app.input_mode == INPUT_BATCH) { return; }
    if (action != GLFW_PRESS) {
        return;
    }

    ListLayout pane = listview_layout();
    if (app.other && !overlay_active(&app) && mx >= TREE_W &&
        mx < pane.viewport_w - pane.dock_w && my >= pane.top &&
        my < pane.top + pane.viewport_h && (mx < pane.x0 || mx >= pane.right)) {
        app_focus_other(&app);
        apply_list_layout(c);
    }
    if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        if (app.confirm.open || overlay_dock_hit(mx, my)) {
            return;
        }
        if (favourites_band_contains(mx, my)) {
            ptrdiff_t fi = favourites_hit(&favourites, mx, my);
            if (fi >= 0) {
                favourites_remove(&favourites, (size_t)fi);
                app.dirty = true;
            }
            return;
        }
        overlay_open_menu(&app, mx, my);
        if (app.menu.has_target && (app.props.open || app.preview.open)) {
            char path[PATH_MAX];
            path_join(path, app.view->cwd, view_entry(app.view, app.menu.target)->name);
            app_follow_path(&app, path);
            if (app.props.open) { app_update_selection_properties(&app); }
        }
        return;
    }

    if (overlay_consume_click(&app, mx, my)) {
        return;
    }

    if (listview_tab_click(&app, mx, my)) {
        return;
    }
    if (favourites_band_contains(mx, my)) {
        ptrdiff_t fi = favourites_hit(&favourites, mx, my);
        if (fi >= 0) {
            app_follow_path(&app, favourites.items[(size_t)fi].path);
            app_open_path(&app, favourites.items[(size_t)fi].path);
        }
        return;
    }

    ListLayout tlay = listview_layout();
    if (mx < TREE_W && my >= tlay.top && my < tlay.top + tlay.viewport_h) {
        char tpath[PATH_MAX];
        if (!tree_target_path(&tree, mx, my, tpath)) {
            return;
        }
        app_follow_path(&app, tpath);
        static double tree_last_time;
        static double tree_last_y = -1.0;
        double now = glfwGetTime();
        double dy = my - tree_last_y;
        bool dbl = tree_last_y >= 0.0 && now - tree_last_time <= 0.35 &&
                   (dy < 0.0 ? -dy : dy) < 26.0;
        if (dbl) {
            app_open_path(&app, tpath);
            tree_last_y = -1.0;
            tree_last_time = 0.0;
        } else {
            app.drag.pending = true;
            app.drag.active = false;
            app.drag.from_tree = true;
            app.drag.collapse_on_release = false;
            snprintf(app.drag.origin_path, sizeof app.drag.origin_path, "%s", tpath);
            app.drag.press_x = mx;
            app.drag.press_y = my;
            tree_last_y = my;
            tree_last_time = now;
        }
        return;
    }

    ListButton button_hit = listview_button_hit(&app, mx, my);
    if (button_hit != LIST_BUTTON_NONE) {
        switch (button_hit) {
        case LIST_BUTTON_BACK:
            app_back(&app);
            break;
        case LIST_BUTTON_FORWARD:
            app_forward(&app);
            break;
        case LIST_BUTTON_UP:
            app_go_up(&app);
            break;
        case LIST_BUTTON_HOME:
            app_home(&app);
            break;
        case LIST_BUTTON_REFRESH:
            app_refresh(&app);
            break;
        case LIST_BUTTON_HIDDEN:
            app_toggle_hidden(&app);
            break;
        case LIST_BUTTON_SEARCH:
            app_filter_begin(&app);
            break;
        case LIST_BUTTON_DELETE:
            overlay_confirm_delete(&app);
            break;
        case LIST_BUTTON_NONE:
            break;
        }
        return;
    }

    if (listview_path_hit(&app, mx, my)) {
        listview_breadcrumb_click(&app, c->font, mx);
        return;
    }

    ptrdiff_t hit = listview_hit(&app, mx, my);
    if (hit >= 0 && (app.props.open || app.preview.open)) {
        char path[PATH_MAX];
        path_join(path, app.view->cwd, view_entry(app.view, hit)->name);
        app_follow_path(&app, path);
    }
    bool shift = (mods & GLFW_MOD_SHIFT) != 0;
    bool ctrl = (mods & GLFW_MOD_CONTROL) != 0;

    static double last_click_time;
    static ptrdiff_t last_click_hit = -1;
    double now = glfwGetTime();
    if (hit >= 0 && hit == last_click_hit && now - last_click_time <= 0.35) {
        listview_activate(&app, (size_t)hit);
        last_click_hit = -1;
        last_click_time = 0.0;
        return;
    }
    last_click_hit = hit;
    last_click_time = now;

    if (hit < 0) {
        listview_click(&app, mx, my, shift, ctrl);
        return;
    }

    app.drag.pending = true;
    app.drag.active = false;
    app.drag.from_tree = false;
    app.drag.origin = hit;
    app.drag.press_x = mx;
    app.drag.press_y = my;
    if (!shift && !ctrl && view_entry(app.view, hit)->selected) {
        app_update_selection_properties(&app);
        app.drag.collapse_on_release = true;  // keep selection for a possible multi-drag
    } else {
        listview_click(&app, mx, my, shift, ctrl);
        app.drag.collapse_on_release = false;
    }
}

static void cursor_pos_cb(GLFWwindow *window, double x, double y) {
    (void)x;
    (void)y;
    double mx = 0.0;
    double my = 0.0;
    cursor_pos_framebuffer(window, &mx, &my);
    app.mouse_x = mx;
    app.mouse_y = my;

    if (app.drag.pending && !app.drag.active) {
        double dx = mx - app.drag.press_x;
        double dy = my - app.drag.press_y;
        if (dx * dx + dy * dy > 36.0) {  // ~6px threshold
            size_t n = app.drag.from_tree
                           ? app_drag_capture_path(&app, app.drag.origin_path)
                           : app_drag_capture(&app, app.drag.origin);
            if (n > 0) {
                app.drag.active = true;
            } else {
                app.drag.pending = false;
            }
        }
    }

    app.dirty = true;
}

static bool vk_ok(VkResult r, const char *what) {
    if (r == VK_SUCCESS) {
        return true;
    }
    fprintf(stderr, "filo: %s failed: VkResult %d\n", what, r);
    errno = EIO;
    return false;
}

static VkExtent2D choose_extent(VkContext *c, const VkSurfaceCapabilitiesKHR *caps) {
    if (caps->currentExtent.width != UINT32_MAX) {
        return caps->currentExtent;
    }

    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(c->window, &w, &h);
    VkExtent2D e = { .width = (uint32_t)w, .height = (uint32_t)h };

    if (e.width < caps->minImageExtent.width) {
        e.width = caps->minImageExtent.width;
    }
    if (e.width > caps->maxImageExtent.width) {
        e.width = caps->maxImageExtent.width;
    }
    if (e.height < caps->minImageExtent.height) {
        e.height = caps->minImageExtent.height;
    }
    if (e.height > caps->maxImageExtent.height) {
        e.height = caps->maxImageExtent.height;
    }
    return e;
}

static VkSurfaceFormatKHR choose_format(VkContext *c) {
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(c->phys, c->surface, &n, NULL);

    VkSurfaceFormatKHR formats[64];
    if (n > 64) {
        n = 64;
    }
    vkGetPhysicalDeviceSurfaceFormatsKHR(c->phys, c->surface, &n, formats);

    for (uint32_t i = 0; i < n; i++) {
        if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM &&
            formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            return formats[i];
        }
    }
    return formats[0];
}

static void destroy_swapchain_objects(VkContext *c) {
    for (uint32_t i = 0; i < c->image_count; i++) {
        if (c->framebuffers[i]) {
            vkDestroyFramebuffer(c->device, c->framebuffers[i], NULL);
            c->framebuffers[i] = VK_NULL_HANDLE;
        }
        if (c->views[i]) {
            vkDestroyImageView(c->device, c->views[i], NULL);
            c->views[i] = VK_NULL_HANDLE;
        }
    }
    if (c->render_pass) {
        vkDestroyRenderPass(c->device, c->render_pass, NULL);
        c->render_pass = VK_NULL_HANDLE;
    }
    if (c->swapchain) {
        vkDestroySwapchainKHR(c->device, c->swapchain, NULL);
        c->swapchain = VK_NULL_HANDLE;
    }
    c->image_count = 0;
}

static int create_render_pass(VkContext *c) {
    VkAttachmentDescription color = {
        .format = c->swapchain_format,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
    };
    VkAttachmentReference color_ref = {
        .attachment = 0,
        .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
    };
    VkSubpassDescription subpass = {
        .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color_ref,
    };
    VkSubpassDependency dep = {
        .srcSubpass = VK_SUBPASS_EXTERNAL,
        .dstSubpass = 0,
        .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
    };
    VkRenderPassCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 1,
        .pAttachments = &color,
        .subpassCount = 1,
        .pSubpasses = &subpass,
        .dependencyCount = 1,
        .pDependencies = &dep,
    };
    return vk_ok(vkCreateRenderPass(c->device, &ci, NULL, &c->render_pass),
                 "vkCreateRenderPass") ? 0 : -1;
}

static int create_swapchain(VkContext *c) {
    VkSurfaceCapabilitiesKHR caps;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(c->phys, c->surface, &caps);

    VkSurfaceFormatKHR format = choose_format(c);
    c->swapchain_format = format.format;
    c->extent = choose_extent(c, &caps);

    uint32_t want = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && want > caps.maxImageCount) {
        want = caps.maxImageCount;
    }
    if (want > MAX_SWAPCHAIN_IMAGES) {
        want = MAX_SWAPCHAIN_IMAGES;
    }

    VkSwapchainCreateInfoKHR ci = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = c->surface,
        .minImageCount = want,
        .imageFormat = c->swapchain_format,
        .imageColorSpace = format.colorSpace,
        .imageExtent = c->extent,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .preTransform = caps.currentTransform,
        .compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .presentMode = VK_PRESENT_MODE_FIFO_KHR,
        .clipped = VK_TRUE,
    };
    if (!vk_ok(vkCreateSwapchainKHR(c->device, &ci, NULL, &c->swapchain),
               "vkCreateSwapchainKHR")) {
        return -1;
    }

    uint32_t n = MAX_SWAPCHAIN_IMAGES;
    if (!vk_ok(vkGetSwapchainImagesKHR(c->device, c->swapchain, &n, c->images),
               "vkGetSwapchainImagesKHR")) {
        return -1;
    }
    c->image_count = n;

    for (uint32_t i = 0; i < c->image_count; i++) {
        VkImageViewCreateInfo vci = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = c->images[i],
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = c->swapchain_format,
            .components = {
                .r = VK_COMPONENT_SWIZZLE_IDENTITY,
                .g = VK_COMPONENT_SWIZZLE_IDENTITY,
                .b = VK_COMPONENT_SWIZZLE_IDENTITY,
                .a = VK_COMPONENT_SWIZZLE_IDENTITY,
            },
            .subresourceRange = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .baseMipLevel = 0,
                .levelCount = 1,
                .baseArrayLayer = 0,
                .layerCount = 1,
            },
        };
        if (!vk_ok(vkCreateImageView(c->device, &vci, NULL, &c->views[i]),
                   "vkCreateImageView")) {
            return -1;
        }
    }

    if (create_render_pass(c) != 0) {
        return -1;
    }

    for (uint32_t i = 0; i < c->image_count; i++) {
        VkFramebufferCreateInfo fci = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = c->render_pass,
            .attachmentCount = 1,
            .pAttachments = &c->views[i],
            .width = c->extent.width,
            .height = c->extent.height,
            .layers = 1,
        };
        if (!vk_ok(vkCreateFramebuffer(c->device, &fci, NULL, &c->framebuffers[i]),
                   "vkCreateFramebuffer")) {
            return -1;
        }
    }
    return 0;
}

static int create_instance(VkContext *c) {
    uint32_t loader_version = VK_API_VERSION_1_0;
    PFN_vkEnumerateInstanceVersion enumerate_instance_version =
        (PFN_vkEnumerateInstanceVersion)vkGetInstanceProcAddr(NULL, "vkEnumerateInstanceVersion");
    if (enumerate_instance_version) {
        (void)enumerate_instance_version(&loader_version);
    }
    if (loader_version < VK_API_VERSION_1_4) {
        fprintf(stderr, "filo: Vulkan 1.4 loader required, found %u.%u.%u\n",
                VK_API_VERSION_MAJOR(loader_version),
                VK_API_VERSION_MINOR(loader_version),
                VK_API_VERSION_PATCH(loader_version));
        errno = ENOSYS;
        return -1;
    }

    uint32_t glfw_n = 0;
    const char **glfw_exts = glfwGetRequiredInstanceExtensions(&glfw_n);
    if (!glfw_exts) {
        errno = ENOSYS;
        return -1;
    }

    uint32_t platform_n = 0;
    const char **platform_exts = platform_vk_instance_extensions(&platform_n);
    const char *exts[32];
    uint32_t n_exts = 0;
    for (uint32_t i = 0; i < glfw_n && n_exts < 32; i++) {
        exts[n_exts++] = glfw_exts[i];
    }
    for (uint32_t i = 0; i < platform_n && n_exts < 32; i++) {
        exts[n_exts++] = platform_exts[i];
    }

    VkApplicationInfo app_info = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "filo",
        .applicationVersion = VK_MAKE_VERSION(0, 1, 0),
        .pEngineName = "filo",
        .engineVersion = VK_MAKE_VERSION(0, 1, 0),
        .apiVersion = VK_API_VERSION_1_4,
    };
    VkInstanceCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .flags = platform_vk_instance_flags(),
        .pApplicationInfo = &app_info,
        .enabledExtensionCount = n_exts,
        .ppEnabledExtensionNames = exts,
    };
    return vk_ok(vkCreateInstance(&ci, NULL, &c->instance), "vkCreateInstance") ? 0 : -1;
}

static bool device_supports_swapchain(VkPhysicalDevice phys) {
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(phys, NULL, &n, NULL);
    VkExtensionProperties props[128];
    if (n > 128) {
        n = 128;
    }
    vkEnumerateDeviceExtensionProperties(phys, NULL, &n, props);
    for (uint32_t i = 0; i < n; i++) {
        if (strcmp(props[i].extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
            return true;
        }
    }
    return false;
}

static int pick_device(VkContext *c) {
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(c->instance, &n, NULL);
    VkPhysicalDevice devices[32];
    if (n > 32) {
        n = 32;
    }
    vkEnumeratePhysicalDevices(c->instance, &n, devices);

    for (uint32_t i = 0; i < n; i++) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(devices[i], &props);
        if (props.apiVersion < VK_API_VERSION_1_4) {
            continue;
        }
        if (!device_supports_swapchain(devices[i])) {
            continue;
        }

        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &qn, NULL);
        VkQueueFamilyProperties queues[64];
        if (qn > 64) {
            qn = 64;
        }
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &qn, queues);

        for (uint32_t q = 0; q < qn; q++) {
            VkBool32 present = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(devices[i], q, c->surface, &present);
            if ((queues[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
                c->phys = devices[i];
                c->queue_family = q;
                return 0;
            }
        }
    }

    fprintf(stderr, "filo: no suitable Vulkan device found\n");
    errno = ENODEV;
    return -1;
}

static int create_device(VkContext *c) {
    float priority = 1.0f;
    VkDeviceQueueCreateInfo qci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = c->queue_family,
        .queueCount = 1,
        .pQueuePriorities = &priority,
    };

    uint32_t platform_n = 0;
    const char **platform_exts = platform_vk_device_extensions(&platform_n);
    const char *exts[16] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    uint32_t n_exts = 1;
    for (uint32_t i = 0; i < platform_n && n_exts < 16; i++) {
        exts[n_exts++] = platform_exts[i];
    }

    VkDeviceCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
        .enabledExtensionCount = n_exts,
        .ppEnabledExtensionNames = exts,
    };
    if (!vk_ok(vkCreateDevice(c->phys, &ci, NULL, &c->device), "vkCreateDevice")) {
        return -1;
    }
    vkGetDeviceQueue(c->device, c->queue_family, 0, &c->queue);
    return 0;
}

static int create_commands_and_sync(VkContext *c) {
    VkCommandPoolCreateInfo pci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = c->queue_family,
    };
    if (!vk_ok(vkCreateCommandPool(c->device, &pci, NULL, &c->cmd_pool),
               "vkCreateCommandPool")) {
        return -1;
    }

    VkCommandBufferAllocateInfo cai = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = c->cmd_pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = MAX_FRAMES_IN_FLIGHT,
    };
    if (!vk_ok(vkAllocateCommandBuffers(c->device, &cai, c->cmd),
               "vkAllocateCommandBuffers")) {
        return -1;
    }

    VkSemaphoreCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkFenceCreateInfo fci = {
        .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
        .flags = VK_FENCE_CREATE_SIGNALED_BIT,
    };
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        if (!vk_ok(vkCreateSemaphore(c->device, &sci, NULL, &c->image_available[i]),
                   "vkCreateSemaphore") ||
            !vk_ok(vkCreateSemaphore(c->device, &sci, NULL, &c->render_finished[i]),
                   "vkCreateSemaphore") ||
            !vk_ok(vkCreateFence(c->device, &fci, NULL, &c->in_flight[i]),
                   "vkCreateFence")) {
            return -1;
        }
    }
    return 0;
}

static int record_commands(VkContext *c, uint32_t frame, uint32_t img, uint32_t vertex_count) {
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    if (!vk_ok(vkBeginCommandBuffer(c->cmd[frame], &bi), "vkBeginCommandBuffer")) {
        return -1;
    }

    VkClearValue clear = { .color = { .float32 = { 0.06f, 0.07f, 0.08f, 1.0f } } };
    VkRenderPassBeginInfo ri = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = c->render_pass,
        .framebuffer = c->framebuffers[img],
        .renderArea = { .offset = { 0, 0 }, .extent = c->extent },
        .clearValueCount = 1,
        .pClearValues = &clear,
    };
    vkCmdBeginRenderPass(c->cmd[frame], &ri, VK_SUBPASS_CONTENTS_INLINE);

    if (c->pipeline && vertex_count > 0) {
        VkViewport viewport = {
            .x = 0.0f,
            .y = 0.0f,
            .width = (float)c->extent.width,
            .height = (float)c->extent.height,
            .minDepth = 0.0f,
            .maxDepth = 1.0f,
        };
        VkRect2D scissor = {
            .offset = { 0, 0 },
            .extent = c->extent,
        };
        PushConstants pc;
        ortho_pixels_to_ndc(pc.mvp, (float)c->extent.width, (float)c->extent.height);

        vkCmdSetViewport(c->cmd[frame], 0, 1, &viewport);
        vkCmdSetScissor(c->cmd[frame], 0, 1, &scissor);
        vkCmdBindPipeline(c->cmd[frame], VK_PIPELINE_BIND_POINT_GRAPHICS,
                          c->pipeline->pipeline);
        vkCmdBindDescriptorSets(c->cmd[frame], VK_PIPELINE_BIND_POINT_GRAPHICS,
                                c->pipeline->pipeline_layout, 0, 1,
                                &c->pipeline->atlas_set, 0, NULL);
        vkCmdPushConstants(c->cmd[frame], c->pipeline->pipeline_layout,
                           VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof pc, &pc);
        VkDeviceSize off = 0;
        vkCmdBindVertexBuffers(c->cmd[frame], 0, 1, &c->pipeline->vbuf[frame], &off);
        vkCmdDraw(c->cmd[frame], vertex_count, 1, 0, 0);
    }

    vkCmdEndRenderPass(c->cmd[frame]);

    return vk_ok(vkEndCommandBuffer(c->cmd[frame]), "vkEndCommandBuffer") ? 0 : -1;
}

int vk_context_init(VkContext *c, int w, int h, const char *title) {
    if (!c) {
        errno = EINVAL;
        return -1;
    }
    *c = (VkContext){};

    if (!glfwInit()) {
        errno = ENOSYS;
        return -1;
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    c->window = glfwCreateWindow(w, h, title, NULL, NULL);
    if (!c->window) {
        errno = ENOSYS;
        vk_context_destroy(c);
        return -1;
    }
    glfwSetWindowUserPointer(c->window, c);
    glfwSetFramebufferSizeCallback(c->window, framebuffer_size_cb);
    glfwSetKeyCallback(c->window, key_cb);
    glfwSetCharCallback(c->window, char_cb);
    glfwSetScrollCallback(c->window, scroll_cb);
    glfwSetMouseButtonCallback(c->window, mouse_button_cb);
    glfwSetCursorPosCallback(c->window, cursor_pos_cb);

    if (create_instance(c) != 0 ||
        !vk_ok(glfwCreateWindowSurface(c->instance, c->window, NULL, &c->surface),
               "glfwCreateWindowSurface") ||
        pick_device(c) != 0 ||
        create_device(c) != 0 ||
        create_swapchain(c) != 0 ||
        create_commands_and_sync(c) != 0) {
        vk_context_destroy(c);
        return -1;
    }
    return 0;
}

void vk_context_set_pipeline(VkContext *c, VkPipeline2D *pipeline) {
    if (c) {
        c->pipeline = pipeline;
    }
}

void vk_context_set_font(VkContext *c, const Font *font) {
    if (c) {
        c->font = font;
    }
}

static int recreate_swapchain(VkContext *c) {
    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(c->window, &w, &h);
    while (w == 0 || h == 0) {
        if (glfwWindowShouldClose(c->window)) {
            return 0;
        }
        glfwWaitEvents();
        glfwGetFramebufferSize(c->window, &w, &h);
    }

    if (!vk_ok(vkDeviceWaitIdle(c->device), "vkDeviceWaitIdle")) {
        return -1;
    }
    destroy_swapchain_objects(c);
    if (create_swapchain(c) != 0) {
        return -1;
    }
    if (c->pipeline) {
        vk_pipeline_destroy(c->pipeline, c);
        if (vk_pipeline_init(c->pipeline, c) != 0 ||
            (c->font && vk_pipeline_upload_font(c->pipeline, c, c->font) != 0)) {
            return -1;
        }
    }
    c->framebuffer_resized = false;
    app.dirty = true;
    return 0;
}

static struct {
    DirWatch *w;
    pthread_t tid;
    bool running;
    char path[PATH_MAX];
    atomic_bool changed;
} g_watch;

static void *watch_thread(void *arg) {
    DirWatch *w = arg;
    while (platform_dirwatch_wait(w)) {
        atomic_store(&g_watch.changed, true);
        glfwPostEmptyEvent();
    }
    return NULL;
}

static void watch_stop(void) {
    if (!g_watch.running) {
        return;
    }
    platform_dirwatch_stop(g_watch.w);
    pthread_join(g_watch.tid, NULL);
    platform_dirwatch_close(g_watch.w);
    g_watch.w = NULL;
    g_watch.running = false;
}

static void watch_start(const char *path) {
    DirWatch *w = platform_dirwatch_open(path);
    if (!w) {
        snprintf(g_watch.path, sizeof g_watch.path, "%s", path);  // remember to avoid retry storms
        return;
    }
    atomic_store(&g_watch.changed, false);
    if (pthread_create(&g_watch.tid, NULL, watch_thread, w) != 0) {
        platform_dirwatch_close(w);
        return;
    }
    g_watch.w = w;
    g_watch.running = true;
    snprintf(g_watch.path, sizeof g_watch.path, "%s", path);
}

void watch_poll(App *app) {
    if (strcmp(g_watch.path, app->view->cwd) != 0) {
        watch_stop();
        watch_start(app->view->cwd);
    }
    if (atomic_load(&g_watch.changed)) {
        atomic_store(&g_watch.changed, false);
        app_auto_refresh(app);
    }
}

void watch_shutdown(void) {
    watch_stop();
}

int render_frame(VkContext *c) {
    uint32_t f = c->frame;
    if (!vk_ok(vkWaitForFences(c->device, 1, &c->in_flight[f], VK_TRUE, UINT64_MAX),
               "vkWaitForFences")) {
        return -1;
    }

    uint32_t img = 0;
    VkResult r = vkAcquireNextImageKHR(c->device, c->swapchain, UINT64_MAX,
                                       c->image_available[f], VK_NULL_HANDLE, &img);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) {
        return recreate_swapchain(c);
    }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) {
        (void)vk_ok(r, "vkAcquireNextImageKHR");
        return -1;
    }

    uint32_t vertex_count = 0;
    if (c->pipeline) {
        apply_list_layout(c);
        app_props_tick(&app);
        app_preview_tick(&app);
        if (app.preview.file.rgba && c->pipeline->preview_version != app.preview.version) {
            if (vk_pipeline_upload_preview(c->pipeline,c,&app.preview.file) != 0) { return -1; }
            c->pipeline->preview_version = app.preview.version;
        }
        app_paste_tick(&app);
        Batch b = vk_pipeline_begin_batch(c->pipeline, f);
        if (c->font) {
            favourites_emit(&b, &favourites, &app, c->font);
            tree_emit(&b, &tree, &app, c->font);
            if (app.other) {
                ListLayout focused = listview_layout();
                ListLayout peer = focused;
                peer.x0 = app.focus_right ? TREE_W : focused.right;
                peer.right = app.focus_right ? focused.x0 : focused.viewport_w - focused.dock_w;
                peer.x_name = peer.x0 + 22;
                listview_set_layout(peer);
                DirectoryView *view = app.view;
                app.view = app.other;
                listview_emit_rows(&b, &app, c->font);
                app.view = view;
                listview_set_layout(focused);
            }
            listview_emit_text(&b, &app, c->font);
            if (app.other) {
                ListLayout lay = listview_layout();
                r2d_draw_rect(&b, app.focus_right ? lay.x0 : lay.right, lay.top, 2, lay.viewport_h, 0xff000000);
            }
            overlay_emit(&b, &app, c->font);
        } else {
            listview_emit(&b, &app);
        }
        vertex_count = r2d_end(&b);
    }
    app.dirty = false;

    if (!vk_ok(vkResetCommandBuffer(c->cmd[f], 0), "vkResetCommandBuffer") ||
        record_commands(c, f, img, vertex_count) != 0 ||
        !vk_ok(vkResetFences(c->device, 1, &c->in_flight[f]), "vkResetFences")) {
        return -1;
    }

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &c->image_available[f],
        .pWaitDstStageMask = &wait_stage,
        .commandBufferCount = 1,
        .pCommandBuffers = &c->cmd[f],
        .signalSemaphoreCount = 1,
        .pSignalSemaphores = &c->render_finished[f],
    };
    if (!vk_ok(vkQueueSubmit(c->queue, 1, &si, c->in_flight[f]), "vkQueueSubmit")) {
        return -1;
    }

    VkPresentInfoKHR pi = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &c->render_finished[f],
        .swapchainCount = 1,
        .pSwapchains = &c->swapchain,
        .pImageIndices = &img,
    };
    r = vkQueuePresentKHR(c->queue, &pi);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR ||
        (r == VK_SUCCESS && c->framebuffer_resized)) {
        return recreate_swapchain(c);
    }
    if (!vk_ok(r, "vkQueuePresentKHR")) {
        return -1;
    }

    c->frame = (f + 1) % MAX_FRAMES_IN_FLIGHT;
    return 0;
}

void vk_context_destroy(VkContext *c) {
    if (!c) {
        return;
    }
    if (c->device) {
        vkDeviceWaitIdle(c->device);
        for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
            if (c->in_flight[i]) {
                vkDestroyFence(c->device, c->in_flight[i], NULL);
            }
            if (c->render_finished[i]) {
                vkDestroySemaphore(c->device, c->render_finished[i], NULL);
            }
            if (c->image_available[i]) {
                vkDestroySemaphore(c->device, c->image_available[i], NULL);
            }
        }
        if (c->cmd_pool) {
            vkDestroyCommandPool(c->device, c->cmd_pool, NULL);
        }
        destroy_swapchain_objects(c);
        vkDestroyDevice(c->device, NULL);
    }
    if (c->surface) {
        vkDestroySurfaceKHR(c->instance, c->surface, NULL);
    }
    if (c->instance) {
        vkDestroyInstance(c->instance, NULL);
    }
    if (c->window) {
        glfwDestroyWindow(c->window);
    }
    glfwTerminate();
    *c = (VkContext){};
}
