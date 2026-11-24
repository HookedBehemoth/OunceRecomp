# The renderer library (namespace hr): the game's files to Vulkan, with no dependency on the zoo's main, the game, the
# runtime or the NVN back end (renderer/). It links the translator (third_party/eden, sirit) and zstd's decoder.
zoo_render_lib = static_library('hookshot_render', files(
    'romfs.cpp', 'assets.cpp', 'bfres.cpp', 'bfsha.cpp', 'select.cpp', 'texstore.cpp',
    'gpu.cpp', 'pool.cpp', 'translate.cpp', 'scene_inputs.cpp', 'model.cpp', 'renderer.cpp'),
  cpp_args: zoo_cpp_args + zoo_sys,
  implicit_include_directories: false,
  dependencies: [zoo_vulkan, zoo_threads],
  link_with: [eden_lib, sirit_lib, zstd_lib],
  pic: true,
  build_by_default: false)
