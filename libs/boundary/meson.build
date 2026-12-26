# What only the game links, not the tests, which have no game: the code of the boundary's declarations (docs/boundary.md), and the files of libs
# that name the game's image (games/oot/patches/image_symbols.h) or give what the tests give themselves. ounce build links libboundary.a
# into the game's executable (ounce/builder/src/commands.rs)
boundary_cpp_args = cxx_include_args + target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG', '-Wall', '-Wextra',
                                 '-Wno-unused-parameter', '-Wno-unused-private-field', '-Wno-missing-field-initializers', '-Wno-invalid-offsetof',
                                 '-fvisibility=hidden', '-ffunction-sections', '-fdata-sections']
boundary_sources = files(
  '../src/agl/agl_ParameterCast.cpp',
  '../src/agl/agl_TexturePoolContext.cpp',
  '../src/engine/engine_Addresses.cpp',
  '../src/engine/engine_ResourceClasses.cpp',
  '../src/engine/engine_System.cpp',
)
boundary_incs = include_directories('../../runtime', '../include/host', '../include/vk', '../../third_party/a64-kit/rt', '../../games/oot/patches')
# (their inventory, boundary.tsv in this build folder: ounce build copies it to work/oot/boundary.tsv when it changed, where the lift reads it
# (ounce/builder/src/tables.rs; never committed). A shard is a translation unit: the folders of libs/include that declare one; the tool
# names a declaration in another folder)
boundary_shards = ['agl', 'engine', 'game', 'gsys', 'guest', 'nn', 'sead', 'tera', 'ui2d']
guest_call_outputs = []
foreach s : boundary_shards
  guest_call_outputs += 'guest_calls_' + s + '.cpp'
endforeach
guest_calls = custom_target('guest_calls',
  output: guest_call_outputs + ['boundary.tsv'],
  depends: settings_headers,
  depfile: 'guest_calls.d',
  command: [ounce_prog, 'tool', 'boundary', '--compdb', meson.project_build_root() / 'compile_commands.json',
            '--flags-of', root / 'libs/src/engine/engine_System.cpp', '--scan', root / 'libs/include',
            '--shards', ','.join(boundary_shards), '--out-dir', '@OUTDIR@',
            '--labels', root / 'games/oot/labels.txt', '--vtables', root / 'games/oot/vtables.txt', '--inventory', meson.current_build_dir() / 'boundary.tsv',
            '--depfile', '@DEPFILE@', '--root', root])
boundary_base_sources = boundary_sources
# (the bodies; the inventory, the last output, is no source)
foreach i : range(boundary_shards.length())
  boundary_sources += guest_calls[i]
endforeach

boundary_lib = static_library('boundary', boundary_sources,
  cpp_args: boundary_cpp_args,
  include_directories: boundary_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  build_by_default: false)

# A twin build's (docs/twin.md; ounce build --twin links it instead of libboundary.a): the same sources, with the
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
            '--flags-of', root / 'libs/src/engine/engine_System.cpp', '--scan', root / 'libs/include',
            '--shards', ','.join(boundary_shards), '--out-dir', '@OUTDIR@', '--twin',
            '--labels', root / 'games/oot/labels.txt', '--vtables', root / 'games/oot/vtables.txt',
            '--depfile', '@DEPFILE@', '--root', root],
  build_by_default: false)

boundary_twin_lib = static_library('boundary_twin', boundary_base_sources + [guest_calls_twin, files('../src/ounce/ounce_NvnProcs.cpp', '../src/ounce/ounce_Twin.cpp', '../src/ounce/ounce_TwinCases.cpp', '../src/ounce/ounce_TwinCore.cpp')],
  cpp_args: boundary_cpp_args,
  include_directories: boundary_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  build_by_default: false)

# A coverage build's (ounce build --coverage; docs/ports.md#coverage): the same sources with libs' profile
# counters (coverage_args), and ounce_Coverage.cpp, which writes the counters into the run folder
boundary_cov_lib = static_library('boundary_cov', boundary_sources + files('../src/ounce/ounce_Coverage.cpp', '../src/ounce/ounce_NvnProcs.cpp'),
  cpp_args: boundary_cpp_args + coverage_args,
  include_directories: boundary_incs,
  implicit_include_directories: false,
  dependencies: [nn_dep],
  build_by_default: false)
