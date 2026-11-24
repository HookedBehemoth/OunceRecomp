# The renderer library (namespace hr): the game's files to Vulkan, with no dependency on the zoo's main, the game, the
# runtime or the NVN back end (renderer/). It links the translator (third_party/eden, sirit) and zstd's decoder.
# (the block layouts the RE notes record, as C++: tools/dump/block_layouts.json -> layouts.h)
zoo_layouts = custom_target('layouts.h',
  input: [files('gen_layouts.py'), root / 'tools/dump/block_layouts.json'],
  output: 'layouts.h',
  command: [python, '-I', '@INPUT0@', '@INPUT1@', '@OUTPUT@'])

# (the zoo's own shaders as SPIR-V headers, <name>_spv.h with the array <name>_spv)
zoo_spv = []
foreach name : ['tonemap']
  zoo_spv += custom_target(name + '_spv.h',
    input: 'shaders' / name + '.comp',
    output: name + '_spv.h',
    depfile: name + '_spv.h.d',
    command: [glslang, '--quiet', '-V', '--target-env', 'vulkan1.3', '--vn', name + '_spv',
              '--depfile', '@DEPFILE@', '-o', '@OUTPUT@', '@INPUT@'])
endforeach

zoo_render_lib = static_library('hookshot_render', zoo_layouts, zoo_spv, files(
    'romfs.cpp', 'assets.cpp', 'bfres.cpp', 'bfsha.cpp', 'select.cpp', 'texstore.cpp',
    'gpu.cpp', 'pool.cpp', 'translate.cpp', 'scene_inputs.cpp', 'model.cpp', 'renderer.cpp'),
  cpp_args: zoo_cpp_args + zoo_sys,
  include_directories: include_directories('.'),
  implicit_include_directories: false,
  dependencies: [zoo_vulkan, zoo_threads],
  link_with: [eden_lib, sirit_lib, zstd_lib],
  pic: true,
  build_by_default: false)
