// The hooks of the ports (hr/port/: the engine functions they call that are not ported), as the renderer's main-view
// cull (Renderer::render) uses them.
#include <cstdio>
#include <cstdlib>

#include "port/param/param_node.h"
#include "port/model/unit_draw.h"

#include "port/os_core.h"

namespace hr::port {

uint64_t hook_os_get_tls_value(uint32_t) { return 0; }
int32_t hook_os_get_current_core_number() { return 0; }

namespace param {

// (the ModelLodParam node's parent: hr's node has none (its fields set on it), so this is not called)
const ParamNode* cast_param_object(const void*, const ParamTypeId&) { return nullptr; }

}  // namespace param

namespace model {
const ModelShape* model_shape_get(const ShadowModel&, uint32_t) { std::abort(); }
uint32_t occl_binding_query(const void*, const void*, render::ProgramEntry*) { std::abort(); }
}  // namespace model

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
