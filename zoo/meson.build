# The zoo (docs/graphics/zoo.md): a standalone executable that loads the game's files (BFRES, BNTX through the prepared
# store, BFSHA with its shader binaries), renders them with the renderer library in render/ and compares the presented
# frames with golden images. No game code, no recompiled code, no NVN. Built only with -Dzoo=true:
#   meson setup --native-file renderer/meson/clang.ini -Dzoo=true build/zoo && meson compile -C build/zoo zoo
# (its own flags: warnings on for our code; the translator's, Sirit's and the header packages' headers as system ones)
zoo_cpp_args = target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG', '-Wall', '-Wextra',
                              '-Wno-unused-parameter', '-Wno-missing-field-initializers']
zoo_sys = []
foreach d : ['third_party/eden/compat', 'third_party/eden', 'third_party/sirit/include', 'third_party/sirit/src',
             'third_party/zstd/lib']
  zoo_sys += ['-isystem', root / d]
endforeach
foreach d : header_dirs
  zoo_sys += ['-isystem', d.startswith('/') ? d : root / d]
endforeach
zoo_vulkan = dependency('vulkan')
zoo_zlib = dependency('zlib')
zoo_threads = dependency('threads')

subdir('render')

executable('zoo', files('captured.cpp', 'main.cpp', 'png.cpp', 'scene.cpp', 'sheet.cpp'),
  cpp_args: zoo_cpp_args + zoo_sys,
  include_directories: include_directories('.'),
  implicit_include_directories: false,
  link_with: zoo_render_lib,
  dependencies: [zoo_vulkan, zoo_zlib, zoo_threads],
  link_args: target_args + ['-fuse-ld=lld'],
  build_by_default: false)
