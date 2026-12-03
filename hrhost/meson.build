# The module with the translated frame (docs/graphics/hr-in-process.md): hookshot_hrhost.so, which ounce build puts
# beside the game's executable and games/oot/patches/hr_host.c opens. It links libs and hr statically and the C++ library
# statically (as ounce_renderer.so does), and exports nothing: its constructor hands the executable its table
# (hr_host_register). What it calls in the executable (hr_host.h HR_HOST_EXE_IMPORTS, and the image's names of
# games/oot/patches/image_symbols.h, HOS_IMAGE_IMPORT) are weak references the loader binds to the executable's exports
# when it is opened; --no-undefined refuses anything else. --gc-sections drops what the frame does not reach: hr's own
# drawing with its Vulkan calls, so the module needs no Vulkan loader.
#   meson compile -C <build dir> hookshot_hrhost
hrhost_cpp_args = cxx_include_args + target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG', '-Wall', '-Wextra',
                                 '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-invalid-offsetof',
                                 '-fvisibility=hidden', '-ffunction-sections', '-fdata-sections']
# (hr is linked whole: its versions of engine functions always stand before libs' weak ones, two of one function are an
# error, and nothing depends on the order of the link. What is not reached is dropped)
hrhost_linked = shared_module('hookshot_hrhost_linked', files('hr_host.cpp', 'spine.cpp', 'spine_draw.cpp', 'spine_depth.cpp', 'spine_foliage.cpp', 'spine_blocks.cpp', 'spine_calls.cpp'),
  cpp_args: hrhost_cpp_args + ['-DHOS_IMAGE_IMPORT'],
  include_directories: include_directories('.', '../runtime', '../games/oot/patches'),
  implicit_include_directories: false,
  link_whole: hr_lib,
  dependencies: [hr_module_dep],
  name_prefix: '',
  link_args: target_args + ['-fuse-ld=lld', '-Wl,-Bsymbolic', '-Wl,--no-undefined', '-Wl,--gc-sections', '-Wl,--exclude-libs,ALL',
                            '-Wl,-Map=' + meson.current_build_dir() / 'hookshot_hrhost.map'] + (get_option('zoo') ? [] : ['-Wl,--strip-debug']) + cxx_link_args,
  build_by_default: false)
# The module, once no unlisted weak function of libs' is in it (weak_check.py; weak_allowed.txt lists the known ones)
custom_target('hookshot_hrhost',
  input: [hrhost_linked, nn_lib, 'weak_allowed.txt'],
  output: 'hookshot_hrhost.so',
  command: [python, '-I', files('weak_check.py'), '@INPUT0@', meson.current_build_dir() / 'hookshot_hrhost.map', '@INPUT1@', '@INPUT2@', '@OUTPUT@'],
  build_by_default: false)
if get_option('zoo')
  # cmp_check (hrhost/cmp_check.cpp): the comparator's core on files (the game's HRCMP1 targets against an hr frame's output).
  #   meson compile -C build/zoo cmp_check
  executable('cmp_check', files('cmp_check.cpp'),
    cpp_args: hrhost_cpp_args,
    implicit_include_directories: false,
    dependencies: [hr_dep],
    link_args: target_args + ['-fuse-ld=lld'],
    build_by_default: false)
endif
