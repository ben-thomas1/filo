# Graphics and frame submission

Filo draws its interface as textured triangles. UI modules decide where to put rows, labels, buttons and thumbnails. They append geometry to a CPU-visible `Batch`. The Vulkan context acquires an image, records commands and presents it. The pipeline owns the persistent GPU resources that those commands reference. [Context](../src/gfx/vk_context.h) · [Pipeline](../src/gfx/vk_pipeline.h)

## Window, device and swapchain

`vk_context_init` initializes GLFW, creates a window without an OpenGL context, installs input callbacks and asks GLFW for the instance extensions required by the window system. Filo requires a Vulkan 1.4 loader and physical device. Device selection checks swapchain support and looks for one queue family supporting both graphics and presentation. The context creates the logical device, queue, swapchain, image views, render pass and a framebuffer for each swapchain image. Presentation uses FIFO. Swapchain image indices identify framebuffers, while the two frame-slot indices identify reusable command buffers, vertex buffers and synchronization objects. [Initialization and image acquisition](../src/gfx/vk_context.c) · [Resource limits](../src/config.h)

## From a rectangle to six vertices

A `Vertex` occupies 20 bytes. It contains two floats for framebuffer position, two floats for atlas coordinates, and four packed color bytes. Compile-time assertions check the size and member offsets against the Vulkan attribute declarations. A rectangle or glyph appends two triangles in painter’s order. If six more vertices would exceed the batch capacity, the helper skips that quad. Each slot holds up to 65,536 quads. [Vertex layout](../src/gfx/renderer2d.h) · [Quad emission and projection](../src/gfx/renderer2d.c) · [Batch tests](../tests/test_renderer2d.c)

`create_vertex_ring` creates one buffer per frame slot and binds them at aligned offsets in one allocation. It prefers device-local memory that is also host-visible and coherent, with a host-visible coherent fallback. The allocation stays mapped. Once the slot fence signals, `vk_pipeline_begin_batch` hands the UI the corresponding write address. The vertex shader applies an orthographic matrix supplied through push constants. The fragment shader multiplies the interpolated vertex color by the sampled atlas color. [Pipeline setup](../src/gfx/vk_pipeline.c) · [Vertex shader](../shaders/quad.vert) · [Fragment shader](../shaders/quad.frag)

## One atlas for solid fills, text and previews

`font_build` rasterizes the 95 printable ASCII glyphs from the embedded TrueType font with stb_truetype. Each glyph records its UV bounds, bitmap size, bearing and advance. Text measurement sums advances. Drawing applies the bearings relative to the supplied baseline and emits a quad for each visible glyph. The width-limited variant stops at the right edge. A reserved white texel supplies the UV for solid-color rectangles. [Font implementation](../src/gfx/text.c) · [Font tests](../tests/test_text.c)

The GPU atlas is a 1,024 × 512 RGBA image. Font upload expands coverage into the alpha channel with white RGB. Glyph packing leaves the bottom 192 rows available for the preview thumbnail. A new RGBA thumbnail is copied into that region when its UI version differs from the version recorded in the pipeline. Both upload paths use a host-visible staging buffer, transition the atlas into transfer-destination layout, issue the copy, and transition back to shader-read layout. The one-shot upload waits for the queue before releasing staging resources. [Atlas packing](../src/gfx/text.c) · [GPU upload](../src/gfx/vk_pipeline.c)

## One frame in execution order

1. Wait for the current slot’s in-flight fence and acquire a swapchain image.
2. Update the layout and collect worker progress. Upload a new thumbnail if needed. Emit favourites, tree, list rows, shared chrome and overlays into the slot’s batch.
3. Reset the command buffer and record the render pass. With a populated batch, bind the pipeline, atlas descriptor and vertex buffer, set viewport and scissor, push the projection matrix and issue one draw.
4. Reset the fence after recording succeeds. Submit the command buffer, waiting on image availability and signaling render completion. Present the acquired image and advance the frame slot.

An out-of-date swapchain on acquire, or an out-of-date, suboptimal or resized surface on presentation, triggers recreation. The context waits for a nonzero framebuffer extent and an idle device, rebuilds swapchain resources and the pipeline, and uploads the font again. Marking the UI dirty schedules a fresh frame. Recording or submission failures propagate to the main loop, which exits and waits for the device before destroying resources. [Frame and resize paths](../src/gfx/vk_context.c) · [Shutdown order](../src/main.c)
