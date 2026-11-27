// The hooks of the ports (hr/port/: the engine functions they call that are not ported), as the renderer's main-view
// cull (Renderer::render) uses them.
#include "port/cull_instances_view.h"
#include "port/cull_occluder.h"
#include "port/instance_lod.h"
#include "port/param_node.h"

namespace hr::port {

// (the sphere object [model+0x90]: hr's instances have no sphere hook, so h[model+0x12] bit 2 and this gate are 0)
uint32_t hook_cull_sphere_gate(const void*) { return 0; }
void hook_cull_sphere_adjust(const void*, SphereHookArgs&) {}

// (f_81236090: the arena commit; hr keeps no arena of visible entries)
void hook_cull_arena_commit(const VisibleList&, int32_t) {}

// (the calling thread's TLS value: 0, outside the loader's range LodGlobals gives)
uint64_t hook_os_get_tls_value(uint32_t) { return 0; }

// (the owner's own vfuncs: hr's owner is the scene, whose slots equal g_84caa3e0 / g_84caa3e8, so this is not called)
int32_t hook_lod_owner_call(uint64_t, const LodOwner*, InstanceViewRecord*, const LodParams* p) { return p->w28; }

// (the ModelLodParam node's parent: hr's node has none (its fields set on it), so this is not called)
const ParamNode* hook_param_object_cast(const void*, const ParamTypeId&) { return nullptr; }

// (the occluder's modes 1 and 2: the occluder hr passes is never tested, O+0x6a0 +inf)
void hook_occluder_rect_mode1(const void*, OccluderRect&, const float[3]) {}
void hook_occluder_rect_mode2(const void*, OccluderRect&, const float[3], const float[3]) {}

}  // namespace hr::port
