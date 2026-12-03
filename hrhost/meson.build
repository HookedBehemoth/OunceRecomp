# hr's module for the game's process (docs/graphics/hr-in-process.md): hookshot_hrhost.so, opened by
# games/oot/patches/hr_host.c at the first use of hr.spine. It links hr statically and the C++ library statically (as
# ounce_renderer.so does), binds its own symbols first (-Bsymbolic) and exports only hr_host.h's functions; its
# constructor hands the executable their table (hr_host_register). What it calls in the executable (hr_host.h
# HR_HOST_EXE_IMPORTS, and the image's names of games/oot/patches/image_symbols.h, HOS_IMAGE_IMPORT) are weak
# references the loader binds to the executable's exports when it is opened; --no-undefined refuses anything else.
# Built only with -Dzoo=true:
#   meson compile -C build/zoo hookshot_hrhost
hrhost_cpp_args = target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG', '-Wall', '-Wextra',
                                 '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-invalid-offsetof',
                                 '-fvisibility=hidden']
# hr's versions of engine functions that libs has only weak, empty versions of (env_port, foliage_ctx_port and
# rendering_mode_port; some end the process when the translated frame reaches them, hr/stand_in.h). Nothing else pulls
# these files in, and without them the empty versions would be used silently
hrhost_strong = ['_ZN2hr23env_handover_from_blockEPKhmxRNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE',
                 '_ZN2hr20foliage_ctx_port_runERKSt6vectorIhSaIhEERNS_14FoliageCtxPortERNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE',
                 '_ZN2hr18rendering_mode_runERKSt6vectorIhSaIhEE']
hrhost_strong_args = []
foreach name : hrhost_strong
  hrhost_strong_args += '-Wl,-u,' + name
endforeach
hrhost_linked = shared_module('hookshot_hrhost_linked', files('hr_host.cpp', 'spine.cpp', 'spine_draw.cpp', 'spine_depth.cpp', 'spine_calls.cpp'),
  cpp_args: hrhost_cpp_args + ['-DHOS_IMAGE_IMPORT'],
  include_directories: include_directories('.', '../runtime', '../games/oot/patches'),
  implicit_include_directories: false,
  dependencies: [hr_dep],
  name_prefix: '',
  link_args: target_args + ['-fuse-ld=lld', '-Wl,-Bsymbolic', '-Wl,--no-undefined', '-static-libstdc++', '-static-libgcc'] + hrhost_strong_args,
  build_by_default: false)
# The module, once no unlisted weak function of libs' is in it (weak_check.py; weak_allowed.txt lists the known ones)
custom_target('hookshot_hrhost',
  input: [hrhost_linked, nn_lib, 'weak_allowed.txt'],
  output: 'hookshot_hrhost.so',
  command: [find_program('python3'), '-I', files('weak_check.py'), '@INPUT0@', '@INPUT1@', '@INPUT2@', '@OUTPUT@'],
  build_by_default: false)
# cmp_check (hrhost/cmp_check.cpp): the comparator's core on files (the game's HRCMP1 targets against an hr frame's output).
#   meson compile -C build/zoo cmp_check
executable('cmp_check', files('cmp_check.cpp'),
  cpp_args: hrhost_cpp_args,
  implicit_include_directories: false,
  dependencies: [hr_dep],
  link_args: target_args + ['-fuse-ld=lld'],
  build_by_default: false)
