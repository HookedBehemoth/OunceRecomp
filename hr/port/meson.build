# The engine ports (hr/port/): whole-function C++ ports of the engine code that decides what a pass is fed, each file's
# header comment giving the function's address range, callers and fields. Inputs are plain structs; the engine
# functions not ported are the hook_* declarations, defined by the integration. No fused multiply-add the code does not
# have: -ffp-contract=off, and std::fma where the engine has fmadd / fmla.
hr_port_lib = static_library('hr_port', files(
    'param_node.cpp', 'instance_lod.cpp', 'cull_visible.cpp', 'cull_occluder.cpp', 'cull_instances_view.cpp',
    'view_block.cpp', 'view_member_copy.cpp', 'material_block.cpp', 'param_convert.cpp', 'param_copy_plain.cpp',
    'param_dirty_spread.cpp', 'sincos_table.cpp', 'material_param_set.cpp', 'model_wind_params.cpp', 'view_clocks.cpp',
    'shape_block.cpp', 'shape_billboard_matrix.cpp',
    'ccs_entry.cpp', 'shape_sphere_world_update.cpp', 'submesh_boxes_world_update.cpp',
    'ccs_model_views.cpp', 'ccs_view_cull_variants.cpp', 'ccs_model_sphere.cpp', 'ccs_cascade_mask.cpp',
    'ccs_query_records.cpp', 'ccs_camera_aabb.cpp',
    'ccs_cascades.cpp', 'camera_aabb_test.cpp', 'cube_record_add.cpp', 'model_cube_cull.cpp',
    'ccs_model80.cpp', 'lds_casters_add.cpp', 'scene_b08_shapes_add.cpp',
    'ccs_shapes.cpp', 'ccs_submesh_runs.cpp', 'cull_frustum_aabb.cpp', 'cull_submesh_next_visible.cpp',
    'rjr_run_loop.cpp', 'rjr_submesh_draw.cpp',
    'cull_occluder_rect_points.cpp', 'cascade_box_test.cpp',
    'env_param_walk.cpp', 'env_param_handle.cpp', 'env_procedural_update.cpp', 'env_procedural_sky.cpp',
    'env_procedural_inputs.cpp', 'env_procedural_light_slots.cpp', 'env_procedural_handle_section.cpp',
    'env_procedural_fog_sets.cpp', 'env_procedural_tail.cpp', 'env_procedural_player_wind.cpp',
    'env_procedural_phases.cpp'),
  cpp_args: ['-std=c++20', '-O2', '-g', '-Wall', '-Wextra', '-Wno-unused-parameter', '-ffp-contract=off',
             '-fno-fast-math'],
  include_directories: include_directories('..'),
  implicit_include_directories: false,
  pic: true,
  build_by_default: false)
hr_port_dep = declare_dependency(link_with: hr_port_lib, include_directories: include_directories('..'))

# The readable forms, by subsystem and engine translation unit; the literal files above stay for one wiring batch.
# A separate library: meson names objects dir_file.cpp.o, which would clash with the literal files' objects.
hr_port_tu_lib = static_library('hr_port_tu', files(
    'lod/instance_lod.cpp', 'param/param_node.cpp',
    'block/billboard.cpp', 'block/param_convert.cpp', 'block/param_dirty.cpp', 'block/shape_world_block.cpp',
    'block/sincos_table.cpp',
    'view/scene_clocks.cpp', 'view/view_camera.cpp', 'view/view_pool.cpp',
    'model/material_param_by_name.cpp', 'model/unit_material_param.cpp', 'model/wind_params.cpp',
    'model/world_matrix.cpp', 'model/unit_draw.cpp',
    'render/job_scheduler.cpp', 'render/job_record.cpp',
    'draw/material_list.cpp', 'draw/run_list.cpp', 'draw/run_list_bound.cpp', 'draw/submesh_range.cpp',
    'draw/submesh_range_tris.cpp',
    'cull/frustum_aabb.cpp', 'cull/camera_aabb.cpp', 'cull/occluder_sphere.cpp', 'cull/cascade_box.cpp',
    'cull/cascade_sphere.cpp',
    'cull/lod_nibble.cpp', 'cull/model_sphere.cpp', 'cull/visible_list.cpp', 'cull/instances_view.cpp',
    'cull/model_views.cpp', 'cull/cube_record.cpp',
    'render/cull_cpu_shapes.cpp', 'model/lds_casters_b.cpp', 'model/scene_b08_shapes.cpp',
    'view/camera_volume.cpp', 'draw/shape_draw_state.cpp',
    'terrain/ground_select.cpp', 'math/logf.cpp', 'block/skeleton_palette_block.cpp',
    'render/occlusion_gated_draw.cpp', 'terrain/ground_select_post.cpp',
    'terrain/work_heap.cpp', 'terrain/ground_draw.cpp', 'terrain/shape_lookup.cpp', 'terrain/view_mask.cpp',
    'render/instance_drawers.cpp', 'render/geometry_mode_set.cpp', 'render/shape_lod_draw.cpp',
    'render/draw_bind_object_ubo.cpp', 'render/draw_precompiled_c.cpp',
    'shadow/cascade_pass_key.cpp', 'shadow/sun_shadow_pass.cpp', 'shadow/sun_shadow_cascades.cpp',
    'render/record_loop_plain.cpp', 'render/ubo_object_bind.cpp', 'render/instance_draws.cpp',
    'water/water_volume_list.cpp', 'env/param_walk.cpp', 'env/env_update.cpp',
    'shadow/depth_shadow_set_init.cpp', 'shadow/sun_shadow_cascade_ranges.cpp',
    'model/instance_set_create.cpp', 'model/shape_item_init.cpp', 'model/shape_item_lod.cpp',
    'model/shape_item_create.cpp', 'model/instance_setup_path_flags.cpp',
    'model/variant_flag.cpp', 'model/shape_pass_bits.cpp', 'model/cascade_mask.cpp',
    'math/sincosf.cpp', 'model/instance_setup_options.cpp', 'shadow/shadow_module_init.cpp',
    'shadow/light_camera.cpp', 'shadow/local_shadow_pass.cpp', 'shadow/local_shadow_entry.cpp',
    'shadow/local_shadow_sources.cpp'),
  cpp_args: ['-std=c++20', '-O2', '-g', '-Wall', '-Wextra', '-Wno-unused-parameter', '-ffp-contract=off',
             '-fno-fast-math'],
  include_directories: include_directories('..'),
  implicit_include_directories: false,
  pic: true,
  build_by_default: false)
hr_port_tu_dep = declare_dependency(link_with: hr_port_tu_lib, include_directories: include_directories('..'))
