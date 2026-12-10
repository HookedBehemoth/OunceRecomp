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
hrhost_sources = files('spine.cpp', 'spine_draw.cpp', 'spine_depth.cpp', 'spine_blocks.cpp', 'spine_submit.cpp', 'spine_system.cpp', 'spine_calls.cpp', 'game_post_effects.cpp', 'game_system.cpp', 'game_texture.cpp', 'game_resource.cpp', 'game_movie.cpp', 'game_options.cpp')
hrhost_incs = include_directories('.', '../runtime', '../games/oot/patches')
# The bodies of the GUEST_CALL declarations of libs and hrhost (guest_call.h; docs/boundary.md), and the boundary's
# inventory, games/oot/boundary.tsv, which the lift reads: rewritten in the checkout when it changes (commit it with the
# declarations that changed it)
# (a translation unit a shard: the folders of libs/include that declare one, and hrhost's own; the tool names a
# declaration in another folder)
boundary_shards = ['agl', 'engine', 'game', 'gsys', 'nn', 'sead', 'tera', 'ui2d', 'hrhost']
guest_call_outputs = []
foreach s : boundary_shards
  guest_call_outputs += 'guest_calls_' + s + '.cpp'
endforeach
guest_calls = custom_target('guest_calls',
  output: guest_call_outputs,
  depfile: 'guest_calls.d',
  command: [ounce_prog, 'tool', 'boundary', '--compdb', meson.project_build_root() / 'compile_commands.json',
            '--flags-of', meson.current_source_dir() / 'spine.cpp', '--scan', root / 'libs/include', '--scan', meson.current_source_dir(),
            '--shards', ','.join(boundary_shards), '--out-dir', '@OUTDIR@',
            '--labels', root / 'games/oot/labels.txt', '--vtables', root / 'games/oot/vtables.txt', '--inventory', root / 'games/oot/boundary.tsv',
            '--depfile', '@DEPFILE@', '--root', root])
hrhost_base_sources = hrhost_sources
hrhost_sources += guest_calls

hrhost_lib = static_library('hrhost', hrhost_sources,
  cpp_args: hrhost_cpp_args + ['-DHR_HOST_STATIC'],
  include_directories: hrhost_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  build_by_default: false)

# A twin build's hrhost (docs/twin.md; ounce build --twin links it instead of libhrhost.a): the same sources, with the
# entries of `ounce tool boundary --twin`, whose replace entries run the game's body against libs' port at a sampled call
# (twin.cpp, twin_core.cpp). It writes no inventory: the normal step does
guest_call_twin_outputs = []
foreach s : boundary_shards
  guest_call_twin_outputs += 'guest_calls_twin_' + s + '.cpp'
endforeach
guest_calls_twin = custom_target('guest_calls_twin',
  output: guest_call_twin_outputs,
  depfile: 'guest_calls_twin.d',
  command: [ounce_prog, 'tool', 'boundary', '--compdb', meson.project_build_root() / 'compile_commands.json',
            '--flags-of', meson.current_source_dir() / 'spine.cpp', '--scan', root / 'libs/include', '--scan', meson.current_source_dir(),
            '--shards', ','.join(boundary_shards), '--out-dir', '@OUTDIR@', '--twin',
            '--labels', root / 'games/oot/labels.txt', '--vtables', root / 'games/oot/vtables.txt',
            '--depfile', '@DEPFILE@', '--root', root],
  build_by_default: false)

hrhost_twin_lib = static_library('hrhost_twin', hrhost_base_sources + [guest_calls_twin, files('twin.cpp', 'twin_core.cpp')],
  cpp_args: hrhost_cpp_args + ['-DHR_HOST_STATIC'],
  include_directories: hrhost_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  build_by_default: false)

# A coverage build's hrhost (ounce build --coverage; docs/ports.md#coverage): the same sources with libs' profile
# counters (coverage_args), and coverage.cpp, which writes the counters into the run folder
hrhost_cov_lib = static_library('hrhost_cov', hrhost_sources + files('coverage.cpp'),
  cpp_args: hrhost_cpp_args + ['-DHR_HOST_STATIC'] + coverage_args,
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
