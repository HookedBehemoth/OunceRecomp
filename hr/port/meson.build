# The engine ports (hr/port/): whole-function C++ ports of the engine code that decides what a pass is fed, each file's
# header comment giving the function's address range, callers and fields. Inputs are plain structs; the engine
# functions not ported are declarations the integration defines (hr/port_hooks.cpp, hr/scene_inputs.cpp). No fused multiply-add the code does not
# have: -ffp-contract=off, and std::fma where the engine has fmadd / fmla.

# By subsystem and engine translation unit.
hr_port_tu_lib = static_library('hr_port_tu', files(
    'lod/instance_lod.cpp', 'param/param_node.cpp',
    'block/billboard.cpp', 'block/param_convert.cpp', 'block/param_dirty.cpp', 'block/shape_world_block.cpp',
    'block/sincos_table.cpp',
    'view/scene_clocks.cpp', 'view/view_camera.cpp', 'view/view_pool.cpp',
    'model/material_param_by_name.cpp', 'model/unit_material_param.cpp', 'model/wind_params.cpp',
    'model/world_matrix.cpp', 'model/unit_draw.cpp',
    'render/job_scheduler.cpp', 'render/job_context.cpp',
    'draw/run_list.cpp', 'draw/run_list_bound.cpp', 'draw/submesh_range.cpp',
    'draw/submesh_range_tris.cpp',
    'cull/frustum_aabb.cpp', 'cull/camera_aabb.cpp', 'cull/occluder_sphere.cpp', 'cull/cascade_box.cpp',
    'cull/cascade_sphere.cpp',
    'cull/lod_nibble.cpp', 'cull/bookkeeping.cpp', 'cull/model_sphere.cpp', 'cull/visible_list.cpp', 'cull/instances_view.cpp',
    'cull/model_views.cpp', 'cull/cube_record.cpp', 'cull/occluder_build.cpp', 'cull/depth_grid.cpp',
    'view/view_camera_m23.cpp',
    'render/cull_cpu_shapes.cpp', 'model/lds_casters_b.cpp', 'model/scene_b08_shapes.cpp',
    'view/camera_volume.cpp', 'view/frustum.cpp', 'view/projection.cpp', 'math/tanf.cpp', 'math/rem_pio2_large.cpp', 'draw/shape_draw_state.cpp',
    'terrain/ground_select.cpp', 'math/logf.cpp', 'math/powf.cpp', 'math/mtx34_inverse.cpp', 'block/skeleton_palette_block.cpp',
    'render/occlusion_gated_draw.cpp', 'terrain/ground_select_post.cpp',
    'terrain/work_heap.cpp', 'terrain/ground_draw.cpp', 'terrain/shape_lookup.cpp',
    'terrain/ground_binds.cpp',
    'terrain/height_sample.cpp',
    'terrain/view_setup.cpp',
    'render/instance_drawers.cpp', 'render/geometry_mode_set.cpp', 'render/shape_lod_draw.cpp',
    'render/draw_bind_object_ubo.cpp', 'render/draw_precompiled_c.cpp',
    'render/record_loop_plain.cpp', 'render/draw_occlusion_helper.cpp', 'render/ubo_object_bind.cpp', 'render/instance_draws.cpp', 'render/draw_shape.cpp',
    'water/water_volume_list.cpp', 'water/view_slots_env_write.cpp', 'water/surface_sim_update.cpp',
    'shadow/depth_shadow_set_init.cpp',
    'math/look_at.cpp',
    'math/mtx44_inverse.cpp',
    'model/instance_set_create.cpp', 'model/shape_item_init.cpp', 'model/shape_item_lod.cpp',
    'model/shape_item_create.cpp', 'model/instance_setup_path_flags.cpp',
    'model/variant_flag.cpp', 'model/shape_pass_bits.cpp', 'model/cascade_mask.cpp',
    'math/sincosf.cpp', 'model/instance_setup_options.cpp', 'shadow/shadow_module_init.cpp', 'shadow/shadow_module_init_tail.cpp',
    'foliage/draw_list.cpp',
    'foliage/unit_placement_file.cpp', 'foliage/task_block_fill.cpp', 'foliage/tex_params.cpp', 'foliage/shoot_params.cpp', 'foliage/shootbranch_params.cpp', 'foliage/param_id_lookup.cpp', 'foliage/task_block_create.cpp', 'foliage/bind_named.cpp',
    
    'model/unit_info_create.cpp', 'param/byml_dict.cpp', 'block/lod_seed_write.cpp',
    'model/probe_point_update.cpp',
    'model/instance_setup_tail.cpp',
    'texture/res_bind_textures.cpp'),
  cpp_args: ['-std=c++20', '-O2', '-g', '-Wall', '-Wextra', '-Wno-unused-parameter', '-Wno-invalid-offsetof', '-ffp-contract=off',
             '-fno-fast-math'],
  include_directories: include_directories('..'),
  implicit_include_directories: false,
  pic: true,
  build_by_default: false)
hr_port_tu_dep = declare_dependency(link_with: hr_port_tu_lib, include_directories: include_directories('..'))
