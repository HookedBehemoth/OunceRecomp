// The hooks of the ports (hr/port/: the engine functions they call that are not ported), as the renderer's main-view
// cull (Renderer::render) uses them.
#include <cstdio>
#include <cstdlib>

#include "port/param/param_node.h"
#include "port/block/billboard.h"
#include "port/block/param_convert.h"
#include "port/block/types.h"
#include "port/model/unit_draw.h"
#include "port/render/cull_cpu_shapes.h"
#include "port/render/job_record.h"

#include "port/os_core.h"

namespace hr::port {

uint64_t hook_os_get_tls_value(uint32_t) { return 0; }
int32_t hook_os_get_current_core_number() { return 0; }

namespace param {

// (the ModelLodParam node's parent: hr's node has none (its fields set on it), so this is not called)
const ParamNode* cast_param_object(const void*, const ParamTypeId&) { return nullptr; }

}  // namespace param

// (hooks of the render ports, unreached: hr/job_record_port.cpp runs on libs/gsys/gsys_JobRecord)
namespace render {
void command_set_pass_state_a(uint64_t, float) { std::abort(); }
void command_set_pass_state_b(uint64_t, float) { std::abort(); }
uint64_t pass_key_mask_function(const PassKey*) { std::abort(); }
void record_loop_specialised(uint32_t, const QueueRecord* const*, int32_t, DrawContext*, uint32_t, uint32_t, uint32_t) { std::abort(); }
void bind_state_group(DrawContext&, const QueueRecord&, uint32_t) { std::abort(); }
void bind_state_class(DrawContext&, const QueueRecord&, uint32_t) { std::abort(); }
void item_draw_self(const ShapeItem*, DrawContext*, uint32_t, uint32_t) { std::abort(); }
void occl_gating_b(const ShapeItem*, const DrawContext*) { std::abort(); }
void occl_gating_c(const void*, const JobHolder*, uint8_t) { std::abort(); }
// (shape_weights_write, the material bind, the block count, occl_gating_a and the command writes the instanced drawers call: there too)
}  // namespace render

namespace model {
const ModelShape* model_shape_get(const ShadowModel&, uint32_t) { std::abort(); }
uint32_t occl_binding_query(const void*, const void*, render::ProgramEntry*) { std::abort(); }
}  // namespace model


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
