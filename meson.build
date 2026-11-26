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

test_path = executable('test_path',
  'tests/test_path.c',
  dependencies: filo_core_dep,
)

test_dir = executable('test_dir',
  'tests/test_dir.c',
  dependencies: filo_core_dep,
)

test_ops = executable('test_ops',
  'tests/test_ops.c',
  dependencies: filo_core_dep,
)

test_info = executable('test_info',
  'tests/test_info.c',
  dependencies: filo_core_dep,
)

test_tree = executable('test_tree',
  'tests/test_tree.c',
  dependencies: filo_core_dep,
)

test_fuzzy = executable('test_fuzzy',
  'tests/test_fuzzy.c',
  dependencies: filo_core_dep,
)

test_watch = executable('test_watch',
  'tests/test_watch.c',
  dependencies: filo_core_dep,
)

test_favourites = executable('test_favourites',
  'tests/test_favourites.c',
  dependencies: filo_core_dep,
)

test_app = executable('test_app',
  'tests/test_app.c',
  dependencies: filo_core_dep,
)

test_renderer2d = executable('test_renderer2d',
  'tests/test_renderer2d.c',
  dependencies: filo_core_dep,
)

test_listview = executable('test_listview',
  'tests/test_listview.c',
  dependencies: filo_core_dep,
)

test_text = executable('test_text',
  'tests/test_text.c',
  dependencies: filo_core_dep,
)

test('path', test_path)
test('dir', test_dir)
test('ops', test_ops)
test('info', test_info)
test('tree', test_tree)
test('fuzzy', test_fuzzy)
test('watch', test_watch)
test('favourites', test_favourites)
test('app', test_app)
test('renderer2d', test_renderer2d)
test('listview', test_listview)
test('text', test_text)
