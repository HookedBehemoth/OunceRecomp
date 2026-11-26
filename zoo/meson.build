# The zoo (docs/graphics/zoo.md): a standalone executable that loads the game's files (BFRES, BNTX through the prepared
# store, BFSHA with its shader binaries), renders them with the renderer library (hr/) and compares the presented
# frames with golden images. It holds only the test orchestration: arguments, scene descriptions and samples, checks,
# goldens, sheets and the captured A/B inputs. No game code, no recompiled code, no NVN. Built only with -Dzoo=true:
#   meson setup --native-file renderer/meson/clang.ini -Dzoo=true build/zoo && meson compile -C build/zoo zoo
# (its own flags: warnings on for our code; the library's system headers come with hr_dep)
zoo_cpp_args = target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG', '-Wall', '-Wextra',
                              '-Wno-unused-parameter', '-Wno-missing-field-initializers']
zoo_zlib = dependency('zlib')

executable('zoo', files('captured.cpp', 'main.cpp', 'png.cpp', 'scene.cpp', 'sheet.cpp'),
  cpp_args: zoo_cpp_args,
  include_directories: include_directories('.'),
  implicit_include_directories: false,
  dependencies: [hr_dep, zoo_zlib],
  link_args: target_args + ['-fuse-ld=lld'],
  build_by_default: false)
