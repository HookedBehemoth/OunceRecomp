# The renderer library (namespace hr): the game's files to Vulkan, with no dependency on the zoo's main, the game, the
# runtime or the NVN back end (renderer/). It links the translator (third_party/eden, sirit) and zstd's decoder.
# (the block layouts the RE notes record, as C++: tools/dump/block_layouts.json -> layouts.h)
zoo_layouts = custom_target('layouts.h',
  input: [files('gen_layouts.py'), root / 'tools/dump/block_layouts.json'],
  output: 'layouts.h',
  command: [python, '-I', '@INPUT0@', '@INPUT1@', '@OUTPUT@'])

# (the zoo's own shaders as SPIR-V headers, <name>_spv.h with the array <name>_spv)
zoo_spv = []
foreach name : ['tonemap', 'task_prep', 'list_sort', 'slot_sum']
  zoo_spv += custom_target(name + '_spv.h',
    input: 'shaders' / name + '.comp',
    output: name + '_spv.h',
    depfile: name + '_spv.h.d',
    command: [glslang, '--quiet', '-V', '--target-env', 'vulkan1.3', '--vn', name + '_spv',
              '--depfile', '@DEPFILE@', '-o', '@OUTPUT@', '@INPUT@'])
endforeach

# (the translation stamp: the translator's and the zoo's translation code's hash, which keys the SPIR-V cache)
zoo_cpp = meson.get_compiler('cpp')
zoo_stamp = custom_target('translate_stamp.h',
  output: 'translate_stamp.h',
  depfile: 'translate_stamp.h.d',
  command: [python, '-I', files('gen_stamp.py'), '@OUTPUT@', '@DEPFILE@', root / 'third_party/eden', root / 'third_party/sirit',
            files('translate.cpp', 'translate.h', root / 'renderer/vk_spv_late.cpp', root / 'renderer/vk_spv_late.h'), '--', zoo_cpp.get_id(), zoo_cpp.version()] + renderer_cpp_args)

zoo_render_lib = static_library('hookshot_render', zoo_layouts, zoo_spv, zoo_stamp, files(
    'romfs.cpp', 'assets.cpp', 'bfres.cpp', 'bfsha.cpp', 'select.cpp', 'meshlet.cpp', 'sharcb.cpp', 'texstore.cpp',
    'gpu.cpp', 'pool.cpp', 'translate.cpp', 'palette.cpp', 'scene_inputs.cpp', 'model.cpp', 'renderer.cpp', 'byml.cpp', 'vfx.cpp', 'bake.cpp', 'probes.cpp', 'shadows.cpp', 'terrain.cpp', 'foliage.cpp', 'sky.cpp',
    'ambient.cpp', root / 'renderer/vk_spv_late.cpp'),
  cpp_args: zoo_cpp_args + zoo_sys,
  include_directories: include_directories('.'),
  implicit_include_directories: false,
  dependencies: [zoo_vulkan, zoo_threads],
  link_with: [eden_lib, sirit_lib, zstd_lib],
  pic: true,
  build_by_default: false)
