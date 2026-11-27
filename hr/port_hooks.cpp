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

}  // namespace hr::port
