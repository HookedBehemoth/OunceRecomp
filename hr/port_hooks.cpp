// The hooks of the ports (hr/port/: the engine functions they call that are not ported), as the renderer's main-view
// cull (Renderer::render) uses them.
#include <cstdlib>

#include "port/cull/instances_view.h"
#include "port/cull/model_sphere.h"
#include "port/cull/visible_list.h"
#include "port/cull/occluder_sphere.h"
#include "port/lod/instance_lod.h"
#include "port/param/param_node.h"
#include "port/cull/cascade_box.h"
#include "port/block/billboard.h"
#include "port/block/param_convert.h"
#include "port/block/types.h"
#include "port/cull/types.h"
#include "port/math/tanf.h"
#include "port/model/unit_draw.h"
#include "port/render/cull_cpu_shapes.h"
#include "port/render/job_record.h"

namespace hr::port {

namespace cull {

// (the query object [model+0x90]: hr's instances have no query object, so h[model+0x12] bit 2 and this gate are 0)
uint32_t query_object_gate(const void*) { return 0; }
void query_object_adjust(const void*, InstanceQuery&) {}

// (cull_arena_commit 0x81236090: hr keeps no arena of visible entries)
void cull_arena_commit(const VisibleList&, int32_t) {}

// (the occluder's modes 1 and 2: the occluder hr passes is never tested, O+0x6a0 +inf)
void cull_occluder_rect_mode1(const void*, OccluderRect&, const float[3]) {}
void cull_occluder_rect_mode2(const void*, OccluderRect&, const float[3], const float[3]) {}

// (the hooks of the other template entries and of the cube and cascade culls, which the library's translation units
// hold beside entry 76: hr calls none of them (entry 76 with flags 0xbe, the model sphere view test without cascades),
// so reaching one is a wiring fault)
void query_object_adjust(const void*, CubeQuery&) { std::abort(); }
const CubeShape* model_shape_at(const CubeModel&, uint32_t) { std::abort(); }
int32_t shape_key_middle(const CubeShape&, uint32_t) { std::abort(); }
QueryRecordTail& instance_record_tail(Instance&, uint32_t) { std::abort(); }
NearViewBits* instance_depth_bits(const Instance&) { std::abort(); }
void cull_instance_lod_flush(Instance&) { std::abort(); }
int32_t model_query_count(const void*) { std::abort(); }
QueryObject* model_query_object(const void*, int32_t) { std::abort(); }
const QueryBlock* query_block_from_handle(uint64_t) { std::abort(); }
bool cull_query_result_read(const QueryBlock*, uint64_t&, int32_t, int32_t) { std::abort(); }
uint64_t cull_query_block_alloc(uint64_t, int32_t) { std::abort(); }
uint64_t cascade_vtable_slot(const CascadeSet*, uint64_t) { std::abort(); }
uint32_t call_cascade_test(uint64_t, const CascadeSet*, const float*, uint32_t, uint32_t) { std::abort(); }

}  // namespace cull

namespace lod {

// (the calling thread's TLS value: 0, outside the loader's range LodGlobals gives)
uint64_t os_get_tls_value(uint32_t) { return 0; }

// (the owner's own vfuncs: hr's owner is the scene, whose slots equal g_84caa3e0 / g_84caa3e8, so this is not called)
int32_t call_owner_lod_function(uint64_t, const SceneLodSettings*, InstanceViewRecord*, const LodQuery* q) { return q->min_lod; }

}  // namespace lod

namespace param {

// (the ModelLodParam node's parent: hr's node has none (its fields set on it), so this is not called)
const ParamNode* cast_param_object(const void*, const ParamTypeId&) { return nullptr; }

}  // namespace param

// (cull/cascade_box.cpp as the cascade passes use it: cascade_box_test and cascade_sphere_bits with the default class
// functions only (hr's F), so reaching a class function call is a wiring fault)
namespace cull {
uint32_t call_cascade_box_function(uint64_t, const SunShadow&, const float*, uint32_t, uint32_t) { std::abort(); }
uint32_t call_cascade_sphere_function(uint64_t, const SunShadow&, const float*, uint32_t, uint32_t) { std::abort(); }
}  // namespace cull

// (render/job_record.cpp and render/cull_cpu_shapes.cpp as hr/submesh_runs.cpp uses them: draw_visible_runs and
// cull_cpu_shapes_submesh_runs only; their draws go through index_buffer_address and
// nvn_command_buffer_draw_elements_instanced (defined in submesh_runs.cpp). The job loop, the state binds, the
// occlusion gates and the shape block writes share their translation units and are not reached: a wiring fault)
namespace render {
void command_set_pass_state_a(uint64_t, float) { std::abort(); }
void command_set_pass_state_b(uint64_t, float) { std::abort(); }
uint64_t pass_key_mask_function(const PassKey*) { std::abort(); }
void record_loop_specialised(uint32_t, const QueueRecord* const*, int32_t, DrawContext*, uint32_t, uint32_t, uint32_t) {
    std::abort();
}
void bind_state_group(DrawContext&, const QueueRecord&, uint32_t) { std::abort(); }
void bind_state_class(DrawContext&, const QueueRecord&, uint32_t) { std::abort(); }
uint32_t model_blocks_per_view(const DrawModel*) { std::abort(); }
void command_reset_counter(uint64_t) { std::abort(); }
void item_draw_self(const ShapeItem*, DrawContext*, uint32_t, uint32_t) { std::abort(); }
void command_set_geometry_mode(uint64_t, uint8_t) { std::abort(); }
uint32_t draw_material_bind(DrawContext*, const ShapeItem*, uint32_t) { std::abort(); }
uint64_t block_buffer_gpu_address(const uint64_t*) { std::abort(); }
void command_report_counter(uint64_t, uint64_t) { std::abort(); }
uint32_t occl_gating_a(const void*, const JobHolder*, uint8_t, uint32_t) { std::abort(); }
void occl_gating_b(const ShapeItem*, const DrawContext*) { std::abort(); }
void occl_gating_c(const void*, const JobHolder*, uint8_t) { std::abort(); }
void command_call_list(uint64_t, const uint64_t*) { std::abort(); }
void command_draw_mesh_tasks(uint64_t, uint32_t, uint32_t) { std::abort(); }
void shape_weights_write(block::ShapeItem*, uint32_t) { std::abort(); }
uint32_t event_sink_has_listeners(uint64_t, Model*) { std::abort(); }
void event_sink_invoke(uint64_t, Model*, const EventRecord*) { std::abort(); }
uint64_t member_function_virtual_target(uint64_t, uint64_t) { std::abort(); }
void member_function_call(uint64_t, uint64_t, const EventRecord*) { std::abort(); }
void event_listener_default(uint64_t, const EventRecord*) { std::abort(); }
void model_shape_pass_bits_build(ShapePassBits*, Model*) { std::abort(); }
void model_anim_step_call(uint64_t, Model*, CullContext*, uint32_t, uint32_t, const FirstView*, uint32_t) { std::abort(); }
float anim_param_function_call(uint64_t, float, float, float, uint64_t) { std::abort(); }
void anim_item_owner_step(uint64_t, AnimItem*) { std::abort(); }
void anim_item_apply(uint64_t, AnimItem*, Model*) { std::abort(); }
void model_shape_spheres_update_call(uint64_t, Model*) { std::abort(); }
const ShapeDef* model_shape_def_get_call(uint64_t, Model*, uint32_t) { std::abort(); }
void model_instance_set_scale_call(uint64_t, Model*, float*, float[3], uint32_t) { std::abort(); }
const Model* model_cast_call(uint64_t, Model*, uint64_t) { std::abort(); }
int32_t cxa_guard_acquire(uint8_t*) { std::abort(); }
void cxa_guard_release(uint8_t*) { std::abort(); }
void model_world_matrix_set_full(SetInstance*, const float*, float*, uint32_t, float) { std::abort(); }
uint32_t instance_buffer_alignment(uint64_t, InstanceBuffer*) { std::abort(); }
void instance_member0_write(InstanceBufferView*, uint32_t, uint64_t) { std::abort(); }
void instance_member_write(InstanceBufferView*, uint32_t, uint64_t, uint32_t) { std::abort(); }
uint32_t nvn_memory_pool_get_flags(uint64_t, uint64_t) { std::abort(); }
void nvn_memory_pool_flush_mapped_range(uint64_t, uint64_t, uint64_t, uint64_t) { std::abort(); }
void blocks_pre_update_call(uint64_t, BlocksModel&, void*) { std::abort(); }
void blocks_update_call(uint64_t, BlocksModel&, void*, const cull::CullView*, int32_t) { std::abort(); }
int32_t blocks_count_call(uint64_t, BlocksModel&) { std::abort(); }
void blocks_unit_update_call(uint64_t, BlocksModel&) { std::abort(); }
void blocks_world_write_billboard(void*, uint32_t, const Mat44&, uint32_t) { std::abort(); }
void blocks_skeleton_palette_write(void*, uint32_t) { std::abort(); }
void blocks_world_write_units(void*, uint32_t) { std::abort(); }
void blocks_shape_list_build(void*, uint32_t) { std::abort(); }
void blocks_material_copy_write(void*, uint32_t) { std::abort(); }
uint32_t blocks_event_has_listeners(uint64_t, BlocksModel&) { std::abort(); }
void blocks_event_invoke(uint64_t, BlocksModel&, const EventRecord*) { std::abort(); }
ShapeListItem* model_shape_item_get_call(uint64_t, const ShapeListModel&, uint16_t) { std::abort(); }
int32_t item_part_count(const ShapeListItem&, int32_t) { std::abort(); }
void item_part_box(const ShapeListItem&, uint32_t, int32_t, float[6]) { std::abort(); }
void item_sphere_get(const ShapeListItem&, float[4]) { std::abort(); }
uint32_t item_lod_test(const ShapeListItem&, ShapeViewLocals&) { std::abort(); }
uint32_t item_pass_word_call(const ShapeListItem&, int32_t) { std::abort(); }
void cull_geometry_slot_alloc(const void*, const void*, uint32_t, int32_t, uint32_t, uint32_t) { std::abort(); }
uint32_t model_mgr_shadow_lists_submit_call(const model::ModelUnk80&, const model::ShadowModel&) { std::abort(); }
void model_scene_b90_update(void*, const model::ShadowModel&) { std::abort(); }
uint32_t cull_occluder_aabb_test(const cull::Occluder&, float, float, float, float, float, float) { std::abort(); }
}  // namespace render

namespace model {
const ModelShape* model_shape_get(const ShadowModel&, uint32_t) { std::abort(); }
uint32_t occl_binding_query(const void*, const void*, render::ProgramEntry*) { std::abort(); }
}  // namespace model

namespace cull {
uint32_t call_model_cube_cull(CubeModel&, CubeFaceSet&, bool) { std::abort(); }
}  // namespace cull

namespace math {
// (tanf's large-argument reduction: |x| >= 0x4dc90fdb, not reached by the frustum ports' fovy halves)
int32_t math_rem_pio2_large(const double*, double*, int32_t, int32_t, int32_t) { std::abort(); }
}  // namespace math

// (the shape slots and the unknown converter: hr/scene_inputs.cpp, as BlankScene::block uses them)
namespace block {
uint8_t* ring_block(RingBuffer*, uint32_t) { std::abort(); }
void ring_block_flush(RingBuffer*, uint32_t) { std::abort(); }
void call_billboard_mode_function(uint32_t, Mat44&, const Mat44&, const Mat44&, const BoneRecord&) { std::abort(); }
}  // namespace block

}  // namespace hr::port
