# The module with the translated frame (docs/graphics/hr-in-process.md): hookshot_hrhost.so, which ounce build puts
# beside the game's executable and games/oot/patches/hr_host.c opens. It links libs statically and the C++ library
# statically (as ounce_renderer.so does), and exports nothing: its constructor hands the executable its table
# (hr_host_register). What it calls in the executable (hr_host.h HR_HOST_EXE_IMPORTS, and the image's names of
# games/oot/patches/image_symbols.h, HOS_IMAGE_IMPORT) are weak references the loader binds to the executable's exports
# when it is opened; --no-undefined refuses anything else: what libs asks of the game and has no body for is a link error, and a
# weak body of libs' fails weak_check.py. spine_system.cpp has the bodies that ask the game. --gc-sections drops what the
# frame does not reach.
#   meson compile -C <build dir> hookshot_hrhost
hrhost_cpp_args = cxx_include_args + target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG', '-Wall', '-Wextra',
                                 '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-invalid-offsetof',
                                 '-fvisibility=hidden', '-ffunction-sections', '-fdata-sections']
hrhost_sources = files('spine.cpp', 'spine_draw.cpp', 'spine_depth.cpp', 'spine_foliage.cpp', 'spine_blocks.cpp', 'spine_submit.cpp', 'spine_system.cpp', 'spine_calls.cpp', 'game_post_effects.cpp', 'game_layer3d.cpp', 'game_layer.cpp', 'game_scene.cpp', 'game_system.cpp', 'game_texture.cpp', 'game_resource.cpp')
hrhost_incs = include_directories('.', '../runtime', '../games/oot/patches')

hrhost_lib = static_library('hrhost', hrhost_sources,
  cpp_args: hrhost_cpp_args + ['-DHR_HOST_STATIC'],
  include_directories: hrhost_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  build_by_default: false)

hrhost_linked = shared_module('hookshot_hrhost_linked', hrhost_sources,
  cpp_args: hrhost_cpp_args + ['-DHOS_IMAGE_IMPORT'],
  include_directories: hrhost_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  name_prefix: '',
  link_args: target_args + ['-fuse-ld=lld', '-Wl,-Bsymbolic', '-Wl,--no-undefined', '-Wl,--gc-sections', '-Wl,--exclude-libs,ALL',
                            '-Wl,-Map=' + meson.current_build_dir() / 'hookshot_hrhost.map'] + (get_option('module_symbols') ? [] : ['-Wl,--strip-debug']) + cxx_link_args,
  build_by_default: false)
# The module, once no unlisted weak function of libs' is in it (weak_check.py; weak_allowed.txt lists the known ones)
custom_target('hookshot_hrhost',
  input: [hrhost_linked, nn_lib, 'weak_allowed.txt'],
  output: 'hookshot_hrhost.so',
  command: [python, '-I', files('weak_check.py'), '@INPUT1@', meson.current_build_dir() / 'hookshot_hrhost.map', '@INPUT2@', '--copy', '@INPUT0@', '@OUTPUT@'],
  build_by_default: false)
