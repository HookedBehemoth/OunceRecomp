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
