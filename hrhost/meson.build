# hr's module for the game's process (docs/graphics/hr-in-process.md): hookshot_hrhost.so, loaded by
# games/oot/patches/hr_host.c with hr.host=1. It links hr statically and the C++ library statically (as
# ounce_renderer.so does), binds its own symbols first (-Bsymbolic), exports only hr_host.h's functions and calls
# nothing in the executable (the log is a function pointer). Built only with -Dzoo=true:
#   meson compile -C build/zoo hookshot_hrhost
hrhost_cpp_args = target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG', '-Wall', '-Wextra',
                                 '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-fvisibility=hidden']
shared_module('hookshot_hrhost', files('hr_host.cpp', 'mirror_draw.cpp', '../zoo/captured.cpp'),
  cpp_args: hrhost_cpp_args,
  include_directories: include_directories('.', '../zoo'),
  implicit_include_directories: false,
  dependencies: [hr_dep],
  name_prefix: '',
  link_args: target_args + ['-fuse-ld=lld', '-Wl,-Bsymbolic', '-Wl,--no-undefined', '-static-libstdc++', '-static-libgcc'],
  build_by_default: false)
# zoo_placed (hrhost/zoo_placed.cpp): the zoo's file-derived placements of a scene, for the model mirror's comparison.
#   meson compile -C build/zoo zoo_placed
executable('zoo_placed', files('zoo_placed.cpp', '../zoo/scene.cpp'),
  cpp_args: hrhost_cpp_args,
  include_directories: include_directories('../zoo'),
  implicit_include_directories: false,
  dependencies: [hr_dep],
  link_args: target_args + ['-fuse-ld=lld'],
  build_by_default: false)
# cmp_check (hrhost/cmp_check.cpp): the comparator's core on files (the game's HRCMP1 targets against an hr frame's output).
#   meson compile -C build/zoo cmp_check
executable('cmp_check', files('cmp_check.cpp'),
  cpp_args: hrhost_cpp_args,
  implicit_include_directories: false,
  dependencies: [hr_dep],
  link_args: target_args + ['-fuse-ld=lld'],
  build_by_default: false)
