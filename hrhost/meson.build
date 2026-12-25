# The translated frame (docs/graphics/hr-in-process.md): libhrhost.a, which ounce build links into the game's executable
# with libs (ounce/builder/src/commands.rs). What it calls in the executable (the game's patches, hr_host.h; the
# runtime, hos.h; the image's names of games/oot/patches/image_symbols.h) are the executable's own functions and data;
# spine_system.cpp has the bodies that ask the game. The weak check of the executable's link
# (ounce/builder/src/weakcheck.rs) holds the weak bodies of libs' it keeps to weak_allowed.txt.
#   ninja -C <build dir> hrhost/libhrhost.a
hrhost_cpp_args = cxx_include_args + target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG', '-Wall', '-Wextra',
                                 '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-invalid-offsetof',
                                 '-fvisibility=hidden', '-ffunction-sections', '-fdata-sections']
hrhost_sources = files('spine.cpp', 'spine_draw.cpp', 'spine_depth.cpp', 'spine_blocks.cpp', 'spine_submit.cpp', 'spine_system.cpp', 'game_post_effects.cpp', 'game_system.cpp', 'game_texture.cpp', 'game_resource.cpp', 'game_movie.cpp', 'game_options.cpp') + files('../libs/src/guest/guest_CallCounts.cpp')
hrhost_incs = include_directories('.', '../runtime', '../libs/include/host', '../renderer/api', '../third_party/a64-kit/rt', '../games/oot/patches')
# The bodies of the GUEST_CALL declarations of libs and hrhost (guest_BoundaryCode.h; docs/boundary.md), and the boundary's
# inventory, boundary.tsv in this build folder: ounce build copies it to work/oot/boundary.tsv when it changed, where the
# lift reads it (ounce/builder/src/tables.rs; never committed)
# (a translation unit a shard: the folders of libs/include that declare one, and hrhost's own; the tool names a
# declaration in another folder)
boundary_shards = ['agl', 'engine', 'game', 'gsys', 'nn', 'sead', 'tera', 'ui2d', 'hrhost']
guest_call_outputs = []
foreach s : boundary_shards
  guest_call_outputs += 'guest_calls_' + s + '.cpp'
endforeach
guest_calls = custom_target('guest_calls',
  output: guest_call_outputs + ['boundary.tsv'],
  depends: settings_headers,
  depfile: 'guest_calls.d',
  command: [ounce_prog, 'tool', 'boundary', '--compdb', meson.project_build_root() / 'compile_commands.json',
            '--flags-of', meson.current_source_dir() / 'spine.cpp', '--scan', root / 'libs/include', '--scan', meson.current_source_dir(),
            '--shards', ','.join(boundary_shards), '--out-dir', '@OUTDIR@',
            '--labels', root / 'games/oot/labels.txt', '--vtables', root / 'games/oot/vtables.txt', '--inventory', meson.current_build_dir() / 'boundary.tsv',
            '--depfile', '@DEPFILE@', '--root', root])
hrhost_base_sources = hrhost_sources
# (the bodies; the inventory, the last output, is no source)
foreach i : range(boundary_shards.length())
  hrhost_sources += guest_calls[i]
endforeach

hrhost_lib = static_library('hrhost', hrhost_sources,
  cpp_args: hrhost_cpp_args,
  include_directories: hrhost_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  build_by_default: false)

# A twin build's hrhost (docs/twin.md; ounce build --twin links it instead of libhrhost.a): the same sources, with the
# entries of `ounce tool boundary --twin`, whose replace entries run the game's body against libs' port at a sampled call
# (libs/src/ounce/ounce_Twin.cpp, ounce_TwinCore.cpp). It writes no inventory: the normal step does
guest_call_twin_outputs = []
foreach s : boundary_shards
  guest_call_twin_outputs += 'guest_calls_twin_' + s + '.cpp'
endforeach
guest_calls_twin = custom_target('guest_calls_twin',
  output: guest_call_twin_outputs,
  depends: settings_headers,
  depfile: 'guest_calls_twin.d',
  command: [ounce_prog, 'tool', 'boundary', '--compdb', meson.project_build_root() / 'compile_commands.json',
            '--flags-of', meson.current_source_dir() / 'spine.cpp', '--scan', root / 'libs/include', '--scan', meson.current_source_dir(),
            '--shards', ','.join(boundary_shards), '--out-dir', '@OUTDIR@', '--twin',
            '--labels', root / 'games/oot/labels.txt', '--vtables', root / 'games/oot/vtables.txt',
            '--depfile', '@DEPFILE@', '--root', root],
  build_by_default: false)

hrhost_twin_lib = static_library('hrhost_twin', hrhost_base_sources + [guest_calls_twin, files('../libs/src/ounce/ounce_Twin.cpp', '../libs/src/ounce/ounce_TwinCore.cpp')],
  cpp_args: hrhost_cpp_args,
  include_directories: hrhost_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  build_by_default: false)

# A coverage build's hrhost (ounce build --coverage; docs/ports.md#coverage): the same sources with libs' profile
# counters (coverage_args), and ounce_Coverage.cpp, which writes the counters into the run folder
hrhost_cov_lib = static_library('hrhost_cov', hrhost_sources + files('../libs/src/ounce/ounce_Coverage.cpp'),
  cpp_args: hrhost_cpp_args + coverage_args,
  include_directories: hrhost_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  build_by_default: false)
