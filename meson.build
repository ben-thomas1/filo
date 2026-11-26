project('filo', 'c',
  default_options: ['c_std=c23', 'warning_level=2'])

add_project_arguments(
  ['-D_DEFAULT_SOURCE', '-D_POSIX_C_SOURCE=200809L'],
  language: 'c',
)

if host_machine.system() == 'darwin'
  add_project_arguments('-D_DARWIN_C_SOURCE', language: 'c')
endif

cc = meson.get_compiler('c')
m = cc.find_library('m', required: false)
threads = dependency('threads')
png = dependency('libpng', required: false)
if not png.found()
  png = dependency('PNG', method: 'cmake')
endif
image_deps = [png, dependency('libturbojpeg')]
glfw = dependency('glfw3')
vk = dependency('vulkan')
glslc = find_program('glslc')

src_inc = include_directories('src')
third_party_inc = include_directories('third_party')

sys = host_machine.system()
platform_src = sys == 'darwin' ? 'src/platform/platform_macos.c' : 'src/platform/platform_linux.c'

core_sources = files(
  'src/fuzzy.c',
  'src/memory.c',
  'src/fs/dir.c',
  'src/fs/info.c',
  'src/fs/ops.c',
  'src/fs/path.c',
  'src/fs/preview.c',
  'src/fs/search.c',
  'src/gfx/renderer2d.c',
  'src/gfx/text.c',
  'src/ui/app.c',
  'src/ui/favourites.c',
  'src/ui/listview.c',
  'src/ui/overlay.c',
  'src/ui/tree.c',
  platform_src,
)

filo_core = static_library('filo_core',
  core_sources,
  c_args: ['--embed-dir=' + (meson.current_source_dir() / 'third_party')],
  include_directories: [src_inc, third_party_inc],
  dependencies: [m, threads] + image_deps,
)

filo_core_dep = declare_dependency(
  include_directories: [src_inc, third_party_inc],
  link_with: filo_core,
  dependencies: [m, threads] + image_deps,
)

spvs = []
foreach shader : ['quad.vert', 'quad.frag']
  spvs += custom_target(shader + '.spv',
    input: 'shaders' / shader,
    output: shader + '.spv',
    command: [glslc, '--target-env=vulkan1.4', '@INPUT@', '-o', '@OUTPUT@'])
endforeach

executable('filo',
  'src/main.c',
  'src/gfx/vk_context.c',
  'src/gfx/vk_pipeline.c',
  spvs,
  c_args: ['--embed-dir=' + meson.current_build_dir()],
  dependencies: [filo_core_dep, glfw, vk],
  install: true,
)

foreach name : ['path', 'dir', 'ops', 'info', 'tree', 'fuzzy', 'watch',
                'favourites', 'app', 'renderer2d', 'listview', 'text']
  suite_exe = executable('test_' + name, 'tests/test_' + name + '.c',
    dependencies: filo_core_dep)
  test(name, suite_exe)
endforeach
