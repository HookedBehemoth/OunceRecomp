// The hooks of the ports (hr/port/: the engine functions they call that are not ported), as the renderer's main-view
// cull (Renderer::render) uses them.
#include <cstdio>
#include <cstdlib>

#include "port/cull/instances_view.h"
#include "port/cull/model_sphere.h"
#include "port/cull/visible_list.h"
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

#include "port/os_core.h"

namespace hr::port {

uint64_t hook_os_get_tls_value(uint32_t) { return 0; }
int32_t hook_os_get_current_core_number() { return 0; }

namespace cull {

// (the query object [model+0x90]: hr's instances have no query object, so h[model+0x12] bit 2 and this gate are 0)
uint32_t query_object_gate(const void*) { return 0; }
void query_object_adjust(const void*, InstanceQuery&) {}

// (cull_arena_commit 0x81236090: hr keeps no arena of visible entries)
void cull_arena_commit(const VisibleList&, int32_t) {}

// (the occluder's modes 1 and 2: the occluder hr passes is never tested, O+0x6a0 +inf)
void cull_occluder_rect_mode1(const void*, OccluderRect&, const float[3]) {}
void cull_occluder_rect_mode2(const void*, OccluderRect&, const float[3], const float[3]) {}

// (the hooks of the other template entries and of the cube and cascade culls, unreached)
void query_object_adjust(const void*, CubeQuery&) { std::abort(); }
const CubeShape* model_shape_at(const CubeModel&, uint32_t) { std::abort(); }
int32_t shape_key_middle(const CubeShape&, uint32_t) { std::abort(); }
// (model_query_count / _object, query_block_from_handle / _handle, cascade_vtable_slot, call_cascade_test,
// instance_record_tail, instance_depth_bits, instance_lod_buffer: hr/cull_shapes_port.cpp)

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
// (render_job_record's hooks, unreached now that hr/job_record_port.cpp runs on libs/gsys/gsys_JobRecord)
void command_set_pass_state_a(uint64_t, float) { std::abort(); }
void command_set_pass_state_b(uint64_t, float) { std::abort(); }
uint64_t pass_key_mask_function(const PassKey*) { std::abort(); }
void record_loop_specialised(uint32_t, const QueueRecord* const*, int32_t, DrawContext*, uint32_t, uint32_t, uint32_t) { std::abort(); }
void bind_state_group(DrawContext&, const QueueRecord&, uint32_t) { std::abort(); }
void bind_state_class(DrawContext&, const QueueRecord&, uint32_t) { std::abort(); }
void item_draw_self(const ShapeItem*, DrawContext*, uint32_t, uint32_t) { std::abort(); }
void occl_gating_b(const ShapeItem*, const DrawContext*) { std::abort(); }
void occl_gating_c(const void*, const JobHolder*, uint8_t) { std::abort(); }
// (region A's and region G's hooks, cull_cpu_shapes_prepare / _blocks, and shape_weights_write: hr/cull_shapes_port.cpp;
// the material bind, the block count, occl_gating_a and the command writes the instanced drawers call: there too)
ShapeListItem* model_shape_item_get_call(uint64_t, const ShapeListModel&, uint16_t) { std::abort(); }
int32_t item_part_count(const ShapeListItem&, int32_t) { std::abort(); }
void item_part_box(const ShapeListItem&, uint32_t, int32_t, float[6]) { std::abort(); }
void item_sphere_get(const ShapeListItem&, float[4]) { std::abort(); }
uint32_t item_lod_test(const ShapeListItem&, ShapeViewLocals&) { std::abort(); }
uint32_t item_pass_word_call(const ShapeListItem&, int32_t) { std::abort(); }
void cull_geometry_slot_alloc(const void*, const void*, uint32_t, int32_t, uint32_t, uint32_t) { std::abort(); }
uint32_t model_mgr_shadow_lists_submit_call(const model::ModelUnk80&, const model::ShadowModel&) { std::abort(); }
void model_scene_b90_update(void*, const model::ShadowModel&) { std::abort(); }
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

#include "gsys/gsys_Occluder.h"

namespace gsys {

// STOPGAP(occluder-rect-modes): the occluder's projection modes 1 and 2 are not ported; hr's occluder (BuildGridOccluder)
// projects in perspective, so these are not reached. A call leaves the rectangle as given and says so once.
static void occluder_mode_reached(int mode) {
    static bool said = false;
    if (!said) said = true, std::fprintf(stderr, "hr: occluder projection mode %d reached (not ported)\n", mode);
}
void CalcOccluderRectMode1(const GridProjSetup&, OccluderRect&, const f32[3]) { occluder_mode_reached(1); }
void CalcOccluderRectMode2(const GridProjSetup&, OccluderRect&, const f32[3], const f32[3]) { occluder_mode_reached(2); }

}  // namespace gsys
