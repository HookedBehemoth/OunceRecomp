# The renderer library (hr/, namespace hr, docs/graphics/zoo.md): the game's files to Vulkan 1.4, with no dependency on
# the zoo (zoo/), the game, the runtime or the NVN back end (renderer/). It links the translator (third_party/eden,
# sirit) and zstd's decoder. A host (the zoo today) links hr_dep and includes its headers as "hr/<name>.h".
# (its own flags: warnings on for our code; the translator's, Sirit's and the header packages' headers as system ones)
hr_cpp_args = cxx_include_args + target_args + ['-D_GNU_SOURCE', '-std=c++20', '-O2', '-g', '-DNDEBUG', '-ffunction-sections', '-fdata-sections', '-Wall', '-Wextra',
                             '-Wno-unused-parameter', '-Wno-missing-field-initializers', '-Wno-invalid-offsetof']
hr_sys = []
foreach d : ['third_party/eden/compat', 'third_party/eden', 'third_party/sirit/include', 'third_party/sirit/src',
             'third_party/zstd/lib']
  hr_sys += ['-isystem', root / d]
endforeach
foreach d : header_dirs
  hr_sys += ['-isystem', d.startswith('/') ? d : root / d]
endforeach
# (the loader, which the zoo links; the module with the translated frame calls no Vulkan function)
hr_vulkan = get_option('zoo') ? dependency('vulkan') : declare_dependency()
hr_threads = dependency('threads')

# (the block layouts the RE notes record, as C++: tools/dump/block_layouts.json -> layouts.h)
hr_layouts = custom_target('layouts.h',
  input: [files('gen_layouts.py'), root / 'tools/dump/block_layouts.json'],
  output: 'layouts.h',
  command: [python, '-I', '@INPUT0@', '@INPUT1@', '@OUTPUT@'])

# (the library's own shaders as SPIR-V headers, <name>_spv.h with the array <name>_spv)
hr_spv = []
foreach name : ['tonemap', 'task_prep', 'list_sort', 'slot_sum']
  hr_spv += custom_target(name + '_spv.h',
    input: 'shaders' / name + '.comp',
    output: name + '_spv.h',
    depfile: name + '_spv.h.d',
    command: [glslang, '--quiet', '-V', '--target-env', 'vulkan1.4', '--vn', name + '_spv',
              '--depfile', '@DEPFILE@', '-o', '@OUTPUT@', '@INPUT@'])
endforeach
foreach name : ['draw_id']   # (fragment stages)
  hr_spv += custom_target(name + '_spv.h',
    input: 'shaders' / name + '.frag',
    output: name + '_spv.h',
    depfile: name + '_spv.h.d',
    command: [glslang, '--quiet', '-V', '--target-env', 'vulkan1.4', '--vn', name + '_spv',
              '--depfile', '@DEPFILE@', '-o', '@OUTPUT@', '@INPUT@'])
endforeach

# (the translation stamp: the translator's and the library's translation code's hash, which keys the SPIR-V cache)
hr_cpp = meson.get_compiler('cpp')
hr_stamp = custom_target('translate_stamp.h',
  output: 'translate_stamp.h',
  depfile: 'translate_stamp.h.d',
  command: [python, '-I', files('gen_stamp.py'), '@OUTPUT@', '@DEPFILE@', root / 'third_party/eden', root / 'third_party/sirit',
            files('translate.cpp', 'translate.h', root / 'renderer/vk_spv_late.cpp', root / 'renderer/vk_spv_late.h'), '--', hr_cpp.get_id(), hr_cpp.version()] + renderer_cpp_args)


# (hr's own drawing, which only the zoo links)
hr_drawing = get_option('zoo') ? files('model.cpp', 'renderer.cpp') : []
hr_lib = static_library('hookshot_render', hr_layouts, hr_spv, hr_stamp, hr_drawing, files(
    'romfs.cpp', 'assets.cpp', 'bfres.cpp', 'bfsha.cpp', 'select.cpp', 'meshlet.cpp', 'sharcb.cpp', 'texstore.cpp',
    'gpu.cpp', 'pool.cpp', 'translate.cpp', 'palette.cpp', 'scene_inputs.cpp', 'submesh_runs.cpp', 'byml.cpp', 'vfx.cpp', 'bake.cpp', 'hidden_boxes_port.cpp', 'probes.cpp', 'shadows.cpp', 'shadow_port.cpp', 'rendering_mode_port.cpp', 'env_port.cpp', 'world_env_port.cpp',
  'foliage_ctx_port.cpp', 'terrain.cpp', 'terrain_records.cpp', 'terrain_port.cpp', 'foliage.cpp', 'foliage_port.cpp', 'foliage_gather_port.cpp',
  'water_port.cpp', 'dof_port.cpp', 'scene_view_jobs.cpp', 'local_shadow_draw.cpp', 'ss_shadow_port.cpp', 'model_setup_port.cpp', 'cull_port.cpp', 'occlusion_inputs.cpp', 'camera_alpha_inputs.cpp', 'pass_draw_sink.cpp', 'stand_in.cpp', 'env_cube_port.cpp', 'local_shadow_port.cpp', 'cull_shapes_port.cpp', 'view_camera_port.cpp', 'vfx_port.cpp', 'queue_jobs_port.cpp', 'job_record_port.cpp', 'sky.cpp',
    'ambient.cpp', 'map.cpp', 'mirror.cpp', 'skeleton.cpp', 'compare.cpp', root / 'renderer/vk_spv_late.cpp', root / 'renderer/vk_barrier_dep.cpp'),
  cpp_args: hr_cpp_args + hr_sys,
  include_directories: include_directories('.'),
  implicit_include_directories: false,
  dependencies: [hr_vulkan.partial_dependency(compile_args: true, includes: true), hr_threads, nn_dep],
  link_with: [eden_lib, sirit_lib, zstd_lib],
  pic: true,
  build_by_default: false)

# (what a host needs: the library, its headers as "hr/<name>.h" (the source root as the include directory), and the
# header packages its headers include (Vulkan, VMA) as system ones)
hr_module_dep = declare_dependency(
  link_with: hr_lib,
  include_directories: include_directories('..'),
  compile_args: hr_sys,
  dependencies: [hr_threads, nn_dep])
hr_dep = declare_dependency(dependencies: [hr_module_dep, hr_vulkan])
