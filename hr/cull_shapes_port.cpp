// cull_cpu_shapes on its port: cull_shapes_port.h.
#include "cull_shapes_port.h"
#include "view_occluder.h"
#include "compute_bind_sink.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>

#include "gsys/gsys_ModelUnit.h"
#include "port/cull/bookkeeping.h"
#include "port/cull/model_sphere.h"
#include "port/cull/model_views.h"
#include "port/lod/instance_lod.h"
#include "port/param/param_node.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "port/render/cull_cpu_shapes.h"
#include "port/render/instance_drawers.h"
#include "port/render/instance_draws.h"
#include "port/render/job_context.h"
#include "port/render/occlusion_gated_draw.h"
#include "job_record_port.h"
#include "port_check.h"

namespace hr {
namespace {

/// A hook the adapter does not provide: thrown through the port, caught per call (the unit is left out, counted by
/// the hook's name)
struct Unreached {
    const char* hook;
};

}  // namespace
}  // namespace hr

// (cull_cpu_shapes_prepare's hooks: the pass bits' rebuild runs gsys::BuildModelShapePassBits on the objects the adapter
// built (the current call's, g_pass); every other hook region A can reach is not provided: it throws Unreached)
namespace hr::port::render {

/// The current call's material set and unit for the pass bits' rebuild (set by the adapter around prepare)
struct PassBuild {
    gsys::PassMaterialSet* set = nullptr;
    gsys::PassUnit* unit = nullptr;
    const ShapePassBits* bits = nullptr;   // (the object the hook must be called with)
    bool ran = false;
};
PassBuild g_pass;

void model_shape_pass_bits_build(ShapePassBits* R, Model*) {
    if (!g_pass.set || R != g_pass.bits) throw hr::Unreached{"model_shape_pass_bits_build (no material set built)"};
    gsys::BuildModelShapePassBits(*g_pass.set, *g_pass.unit);
    g_pass.ran = true;
}

uint32_t event_sink_has_listeners(uint64_t, Model*) { throw hr::Unreached{"event_sink_has_listeners"}; }
void event_sink_invoke(uint64_t, Model*, const EventRecord*) { throw hr::Unreached{"event_sink_invoke"}; }
uint64_t member_function_virtual_target(uint64_t, uint64_t) { throw hr::Unreached{"member_function_virtual_target"}; }
void member_function_call(uint64_t, uint64_t, const EventRecord*) { throw hr::Unreached{"member_function_call"}; }
void event_listener_default(uint64_t, const EventRecord*) { throw hr::Unreached{"event_listener_default"}; }
void model_anim_step_call(uint64_t, Model*, CullContext*, uint32_t, uint32_t, const FirstView*, uint32_t) {
    throw hr::Unreached{"model_anim_step_call (vfunc +0x2a0)"};
}
float anim_param_function_call(uint64_t, float, float, float, uint64_t) { throw hr::Unreached{"anim_param_function_call"}; }
void anim_item_owner_step(uint64_t, AnimItem*) { throw hr::Unreached{"anim_item_owner_step"}; }
void anim_item_apply(uint64_t, AnimItem*, Model*) { throw hr::Unreached{"anim_item_apply"}; }
void model_shape_spheres_update_call(uint64_t, Model*) { throw hr::Unreached{"model_shape_spheres_update_call (vfunc +0x2e8)"}; }
const ShapeDef* model_shape_def_get_call(uint64_t, Model*, uint32_t) { throw hr::Unreached{"model_shape_def_get_call"}; }
void model_instance_set_scale_call(uint64_t, Model*, float*, float[3], uint32_t) { throw hr::Unreached{"model_instance_set_scale_call"}; }
const Model* model_cast_call(uint64_t, Model*, uint64_t) { throw hr::Unreached{"model_cast_call"}; }
int32_t cxa_guard_acquire(uint8_t*) { throw hr::Unreached{"cxa_guard_acquire"}; }
void cxa_guard_release(uint8_t*) { throw hr::Unreached{"cxa_guard_release"}; }
void model_world_matrix_set_full(SetInstance*, const float*, float*, uint32_t, float) { throw hr::Unreached{"model_world_matrix_set_full"}; }
uint32_t instance_buffer_alignment(uint64_t, InstanceBuffer*) { throw hr::Unreached{"instance_buffer_alignment"}; }
void instance_member0_write(InstanceBufferView*, uint32_t, uint64_t) { throw hr::Unreached{"instance_member0_write"}; }
void instance_member_write(InstanceBufferView*, uint32_t, uint64_t, uint32_t) { throw hr::Unreached{"instance_member_write"}; }
uint32_t nvn_memory_pool_get_flags(uint64_t, uint64_t) { throw hr::Unreached{"nvn_memory_pool_get_flags"}; }
void nvn_memory_pool_flush_mapped_range(uint64_t, uint64_t, uint64_t, uint64_t) { throw hr::Unreached{"nvn_memory_pool_flush_mapped_range"}; }

}  // namespace hr::port::render

// (cull_cpu_shapes_blocks' hooks (region G): while the adapter runs it (g_blocks), the unit writers the default unit
// update calls run their ports on the adapter's host objects (f_8002a5a0: ubo_shape_block_write of [model+0xf8], the
// skeleton palette; shape_world_write_units; shape_world_write_billboard). The model's other vfuncs, the shapes'
// instance list build, shape_weights_write and the model event are not provided: they throw Unreached)
namespace hr {
struct BlocksHost {
    port::block::ShapeModel* shape_model = nullptr;      // (the hooks' model + 0xd8)
    const nn::g3d::SkeletonObj* palette = nullptr;       // (its skeleton [+0x20] as nn::g3d::SkeletonObj)
    std::deque<std::vector<float>>* palette_blocks = nullptr;
    bool palette_written = false;
    // (the host slot records' map counters (u32 at +0x10, scene_inputs.cpp's map_shape_slot), and which slots
    // shape_world_write_units mapped)
    std::vector<uint32_t*> counters;
    std::vector<bool> units_mapped;
    // (the materials the adapter built from tags 78 / 79: ubo_material_copy_write runs on these only)
    std::vector<const void*> materials;
    uint32_t materials_written = 0;
    std::vector<const void*> materials_failed;   // (a converter that is not ported was reached: the copy is not used)
    std::map<uint64_t, size_t> converters_left;  // (those converters' guest addresses)
};
BlocksHost* g_blocks = nullptr;
/// (set while region G's ubo_material_copy_write runs: hr/scene_inputs.cpp's call_unknown_param_converter throws
/// UnportedConverter then instead of aborting, and the adapter drops that material's copy)
thread_local bool g_material_copy_active = false;
/// (region G's material copies over the present: materials built, copies the port wrote, materials not handed over)
struct MaterialCopyStats {
    size_t built = 0, written = 0, missing = 0;
    std::map<std::string, size_t> why;
};
MaterialCopyStats g_material_stats;
}  // namespace hr

namespace hr::port::render {
void blocks_pre_update_call(uint64_t, BlocksModel&, void*) { throw hr::Unreached{"the model's vfunc +0x2b0 (region G's pre-update)"}; }
void blocks_update_call(uint64_t, BlocksModel&, void*, const cull::CullView*, int32_t) {
    throw hr::Unreached{"the model's vfunc +0x2a8 other than g_84ca3150 (region G's update)"};
}
int32_t blocks_count_call(uint64_t, BlocksModel&) { throw hr::Unreached{"the model's count vfunc +0x1e8 / +0xc8 other than the default (region G)"}; }
void blocks_unit_update_call(uint64_t, BlocksModel&) { throw hr::Unreached{"the model's vfunc +0x320 other than g_84ca3160 (region G's unit update)"}; }
void blocks_world_write_billboard(void* sm, uint32_t view, const Mat44& v, uint32_t copy) {
    if (!g_blocks || sm != g_blocks->shape_model) throw hr::Unreached{"shape_world_write_billboard outside region G's run"};
    if (!g_blocks->shape_model->skeleton->bones || !g_blocks->shape_model->skeleton->records)
        throw hr::Unreached{"shape_world_write_billboard without the skeleton's bones / records (tag 60)"};
    shape_world_write_billboard(*g_blocks->shape_model, view, v, copy);
}
void blocks_skeleton_palette_write(void* sm, uint32_t copy) {
    if (!g_blocks || sm != g_blocks->shape_model) throw hr::Unreached{"f_8002a5a0 outside region G's run"};
    if (!g_blocks->palette || !g_blocks->palette_blocks || copy >= g_blocks->palette_blocks->size())
        throw hr::Unreached{"f_8002a5a0 without the skeleton's palette inputs (tag 60)"};
    g_blocks->palette->CalculateMtxBlock((*g_blocks->palette_blocks)[copy].data());
    g_blocks->palette_written = true;
}
void blocks_world_write_units(void* sm, uint32_t copy) {
    if (!g_blocks || sm != g_blocks->shape_model) throw hr::Unreached{"shape_world_write_units outside region G's run"};
    for (uint32_t* c : g_blocks->counters) *c = 0;
    shape_world_write_units(*g_blocks->shape_model, copy);
    g_blocks->units_mapped.assign(g_blocks->counters.size(), false);
    for (size_t i = 0; i < g_blocks->counters.size(); i++) g_blocks->units_mapped[i] = *g_blocks->counters[i] != 0;
}
void blocks_shape_list_build(void*, uint32_t) { throw hr::Unreached{"shape_list_build_instance 0x806002e0 (a shape's instance list, region G)"}; }
// (ubo_material_copy_write 0x8009b7b0 on its port for a material the adapter built (tags 78 / 79): the copy's buffer is
// the handed-over block of that copy (nvn_buffer_map: the handle is the host address), written in place; a material not
// handed over is skipped (counted at the build))
void blocks_material_copy_write(void* mat, uint32_t copy) {
    if (!g_blocks) throw hr::Unreached{"ubo_material_copy_write outside region G's run"};
    if (!mat) return;
    if (std::find(g_blocks->materials.begin(), g_blocks->materials.end(), mat) == g_blocks->materials.end())
        throw hr::Unreached{"ubo_material_copy_write on a material the adapter did not build"};
    const uint8_t before = static_cast<block::Material*>(mat)->dirty.copy_dirty;
    const bool always = static_cast<block::Material*>(mat)->shading->always_write != 0;
    g_material_copy_active = true;
    try {
        ubo_material_copy_write(*static_cast<block::Material*>(mat), copy);
    } catch (const hr::UnportedConverter& e) {
        g_material_copy_active = false;
        g_blocks->materials_failed.push_back(mat), g_blocks->converters_left[e.fn]++;
        return;
    }
    g_material_copy_active = false;
    if ((before >> (copy & 31) & 1) || always) g_blocks->materials_written++;
}
uint32_t blocks_event_has_listeners(uint64_t, BlocksModel&) { throw hr::Unreached{"the model event's sink (region G, kind 5)"}; }
void blocks_event_invoke(uint64_t, BlocksModel&, const EventRecord*) { throw hr::Unreached{"the model event's sink (region G, kind 5)"}; }
void shape_weights_write(block::ShapeItem*, uint32_t) { throw hr::Unreached{"shape_weights_write f_814e7dc0 (a shape's weight words)"}; }
}  // namespace hr::port::render

// (the view loop's hooks, cull_model_views: while the adapter runs a call (g_views), the model's query objects are its
// shape items (the default vfuncs +0x1e8 / +0x1f0, model_shape_item_count / _get), the query blocks the handed-over
// ones by their guest address, the cascade set's member functions the handed-over resolved ones; outside it reaching
// one is a wiring fault, as before)
namespace hr {
struct ViewsHooks {
    const void* self = nullptr;                              // the ViewsModel::self the hooks are called with
    std::vector<port::cull::QueryObject>* items = nullptr;   // the shape items as query objects
    // (the host query pool's block ring, at the engine ring's guest address: handle = ring + 0x80 i)
    port::cull::QueryBlock* ring = nullptr;
    uint64_t ring_address = 0;
    uint32_t ring_count = 0;
    uint64_t sphere_resolved = 0, box_resolved = 0;          // the cascade set's resolved member functions
    // (the instance set's per-view cull: the adapter's call into cull_instances_view_call)
    uint32_t (*instances)(void* c, uint32_t entry, port::cull::ViewCullRecord& r, int32_t count, uint32_t flags16, int32_t arena) = nullptr;
    void* instances_ctx = nullptr;
};
ViewsHooks* g_views = nullptr;

/// The snapshot address of an image global: the patch snaps image slots at their relocated host address
/// (hos_img_addr), so the address is moved by the image record (tag 52, requested: {u64 hos_img_addr(base), u64 base}).
/// 0 when the record is missing.
uint64_t image_address(const GuestObjects& go, uint64_t orig) {
    for (const GuestObjects::Range* r : go.records((GuestTag)52)) {
        if (r->bytes.size() < 16) continue;
        uint64_t host, base;
        std::memcpy(&host, r->bytes.data(), 8), std::memcpy(&base, r->bytes.data() + 8, 8);
        if (orig >= base) return host + (orig - base);
    }
    return 0;
}

/// (b2) An instance's host objects beside its cull::Instance (the hooks find them by the instance's address)
struct InstanceHost {
    uint64_t guest = 0;   // (its record I)
    port::cull::Instance inst;
    std::vector<port::cull::InstanceViewRecord> records;   // per view index
    std::vector<port::cull::QueryRecordTail> tails;        // per view index (the records' +0x20..+0x3f)
    std::deque<uint8_t> forced;                            // forced LOD bytes the records point at
    std::array<float, 4> sphere{};
    port::cull::NearViewBits near;
    bool has_near = false;
    port::cull::LodBufferVtable buffer_vt;
    port::cull::LodBuffer buffer;
    std::vector<uint8_t> buffer_map;   // (host mapping of the instance buffer: the flush's writes, not checked)
    // (the LOD subject: its resource readiness and the unit's LOD parameters)
    port::cull::InstanceResource res;
    port::lod::ResourceSlot slot;
    port::lod::ResourceOwner owner;
    uint8_t loaded = 0;
    port::lod::ResourceHandle handle;
    std::deque<port::lod::ResourceLoadState> states;
    std::vector<port::lod::ResourceDependency> deps;
    port::lod::ModelUnit unit;
    port::lod::ModelUnitParams up;
    port::lod::ModelLodParams Q;
};
std::map<const port::cull::Instance*, InstanceHost*> g_instance_hosts;
InstanceHost& instance_host(const port::cull::Instance& i) {
    const auto it = g_instance_hosts.find(&i);
    if (it == g_instance_hosts.end()) std::abort();
    return *it->second;
}
}  // namespace hr

namespace hr::port::cull {

int32_t model_query_count(const void* m) {
    if (!hr::g_views || m != hr::g_views->self) std::abort();
    return (int32_t)hr::g_views->items->size();
}
QueryObject* model_query_object(const void* m, int32_t j) {
    if (!hr::g_views || m != hr::g_views->self || j < 0 || (size_t)j >= hr::g_views->items->size()) std::abort();
    return &(*hr::g_views->items)[(size_t)j];
}
const QueryBlock* query_block_from_handle(uint64_t h) {
    if (!hr::g_views) std::abort();
    if (!h) return nullptr;
    const hr::ViewsHooks& v = *hr::g_views;
    if (h < v.ring_address || (h - v.ring_address) % 0x80 || (h - v.ring_address) / 0x80 >= v.ring_count)
        throw hr::Unreached{"query_block_from_handle (a handle outside the pool's block ring)"};
    return &v.ring[(h - v.ring_address) / 0x80];
}
uint64_t query_block_handle(const QueryBlock& b) {
    if (!hr::g_views) std::abort();
    const hr::ViewsHooks& v = *hr::g_views;
    if (&b < v.ring || &b >= v.ring + v.ring_count) throw hr::Unreached{"query_block_handle (a block outside the pool's ring)"};
    return v.ring_address + 0x80ull * (uint64_t)(&b - v.ring);
}
void query_object_adjust(const void*, ModelQuery&) { throw hr::Unreached{"query_object_adjust (the model's query object)"}; }
uint32_t call_instances_view(uint32_t entry, const ViewsModel& m, ViewCullRecord& r, int32_t count, const CullCalc*, uint32_t flags16,
                             int32_t arena) {
    if (!hr::g_views || m.self != hr::g_views->self) std::abort();
    if (!hr::g_views->instances) throw hr::Unreached{"call_instances_view (no instance set built)"};
    return hr::g_views->instances(hr::g_views->instances_ctx, entry, r, count, flags16, arena);
}
QueryRecordTail& instance_record_tail(Instance& i, uint32_t view) {
    hr::InstanceHost& h = hr::instance_host(i);
    if (view >= h.tails.size()) std::abort();
    return h.tails[view];
}
NearViewBits* instance_depth_bits(const Instance& i) {
    hr::InstanceHost& h = hr::instance_host(i);
    return h.has_near ? &h.near : nullptr;
}
const LodBuffer& instance_lod_buffer(const Instance& i) { return hr::instance_host(i).buffer; }
uint64_t cascade_vtable_slot(const CascadeSet*, uint64_t) {
    if (!hr::g_views) std::abort();
    throw hr::Unreached{"cascade_vtable_slot (a virtual cascade test)"};
}
uint32_t call_cascade_test(uint64_t, const CascadeSet*, const float*, uint32_t, uint32_t) {
    if (!hr::g_views) std::abort();
    throw hr::Unreached{"call_cascade_test (a non-default cascade test)"};
}

}  // namespace hr::port::cull

// (the instanced drawer's hooks, draw_occlusion_gated_b and the instance loops (render/occlusion_gated_draw.h,
// render/instance_drawers.h, render/instance_draws.h) as set_draws_run calls them: the instances' uniform objects, the
// instance set and the pass view's camera are the adapter's host objects; a uniform object's lookup names the instance
// whose draw follows, the draws (the LOD's precompiled list, the LOD mesh, the stored list, mesh tasks) record it with
// their LOD. The command writes are hr's to make: no-ops here. Outside a drawer run they are a wiring fault)
namespace hr {
namespace {
struct DrawerRecorder {
    const port::render::InstanceDrawSet* set = nullptr;
    uint64_t set_handle = 0;
    std::map<std::pair<uint64_t, uint32_t>, uint64_t> instance_of;   // (uniform object handle, element) -> the instance I
    std::map<uint64_t, port::render::UniformObject> objects;   // the handle's host stand-in
    uint64_t object = 0;                                       // the handle last looked up
    std::map<uint64_t, uint32_t> index_of_function;           // the drawer table: function -> entry index
    port::render::InstanceProgramLocations locations;
    port::render::BoundProgram program;
    port::render::PassViewCamera camera;
    uint32_t camera_view = 0;
    const port::render::LodDrawList* lists = nullptr;          // the current item's LOD lists
    uint32_t list_count = 0;
    std::map<uint64_t, port::render::QueryReportBlock> blocks;
    std::map<uint64_t, port::render::InstanceConditionalBlock> conditional;   // Instance::unk_90 -> its view bits
    std::vector<uint8_t> block_flags = std::vector<uint8_t>(0x10000);
    bool have_current = false;
    uint64_t current = 0;
    std::map<uint64_t, int>* out = nullptr;
    void draw(int lod) {
        if (!have_current) throw Unreached{"an instanced draw before any instance's uniform object"};
        (*out)[current] = lod;
    }
};
DrawerRecorder* g_drawer = nullptr;
// (the LOD mesh stand-ins' index buffers: LOD l's is &kLodTag[l])
const uint8_t kLodTag[16] = {};
DrawerRecorder& drawer(const char* hook) {
    if (!g_drawer) std::abort();
    (void)hook;
    return *g_drawer;
}
}  // namespace

bool cull_port_drawer_active() { return g_drawer != nullptr; }
bool cull_port_drawer_index_buffer(const void* buffer) {
    if (!g_drawer) return false;
    const auto* p = static_cast<const uint8_t*>(buffer);
    if (p < kLodTag || p >= kLodTag + sizeof kLodTag) throw Unreached{"a LOD mesh draw of another index buffer"};
    g_drawer->draw((int)(p - kLodTag));
    return true;
}
}  // namespace hr

namespace hr::port::render {
const cull::InstanceSet* instance_set_from_handle(uint64_t handle) {
    hr::DrawerRecorder& d = hr::drawer("instance_set_from_handle");
    if (handle != d.set_handle) throw hr::Unreached{"instance_set_from_handle (another model's instance set)"};
    return d.set;
}
const UniformObject* uniform_object_from_handle(uint64_t handle) {
    hr::DrawerRecorder& d = hr::drawer("uniform_object_from_handle");
    const auto it = d.objects.find(handle);
    if (it == d.objects.end()) throw hr::Unreached{"uniform_object_from_handle (an object of no instance of the set)"};
    d.object = handle;
    return &it->second;
}
QueryReportBlock* query_report_block_from_handle(uint64_t handle) {
    hr::DrawerRecorder& d = hr::drawer("query_report_block_from_handle");
    if (!handle) return nullptr;
    QueryReportBlock& b = d.blocks[handle];
    b.slot_flags = d.block_flags.data();   // (the report bookkeeping: hr's scratch; flag_count 0)
    return &b;
}
const InstanceConditionalBlock* instance_conditional_block_from_handle(uint64_t handle) {
    hr::DrawerRecorder& d = hr::drawer("instance_conditional_block_from_handle");
    if (!handle) return nullptr;
    const auto it = d.conditional.find(handle);
    if (it == d.conditional.end()) throw hr::Unreached{"instance_conditional_block_from_handle (a block of no instance)"};
    return &it->second;
}
// (job_viewport_set: not called by the drawer's context setup; a render job's (hr/job_record_port.cpp) writes commands
// only, hr's to make)
void command_set_scissor(uint64_t, int32_t, int32_t, int32_t, int32_t) { if (!hr::job_hooks::active()) std::abort(); }
void command_set_viewport(uint64_t, int32_t, int32_t, int32_t, int32_t) { if (!hr::job_hooks::active()) std::abort(); }
void command_set_depth_range(uint64_t, float, float) { if (!hr::job_hooks::active()) std::abort(); }
uint64_t instance_set_virtual_drawer(const cull::InstanceSet*, int64_t, uint64_t) { throw hr::Unreached{"instance_set_virtual_drawer"}; }
void instance_set_drawer_call(uint64_t function, const cull::InstanceSet* set, int64_t this_adjust, InstanceDrawContext* ctx,
                              const ShapeItem* item, uint32_t lod, uint32_t mask) {
    hr::DrawerRecorder& d = hr::drawer("instance_set_drawer_call");
    if (this_adjust != 0) throw hr::Unreached{"instance_set_drawer_call with an adjust"};
    const auto it = d.index_of_function.find(function);
    if (it == d.index_of_function.end()) throw hr::Unreached{"instance_set_drawer_call (a function not in the table)"};
    instance_drawer_call(it->second, static_cast<const InstanceDrawSet&>(*set), *ctx, *item, (int32_t)lod, mask);
}
int32_t instance_drawer_elsewhere(uint32_t, const InstanceDrawSet*, InstanceDrawContext*, const ShapeItem*, int32_t, uint32_t) {
    throw hr::Unreached{"instance_drawer_elsewhere (a visible-list loop through the table)"};
}
uint32_t uniform_object_alignment(uint64_t, const UniformObject*) { throw hr::Unreached{"uniform_object_alignment (a virtual alignment)"}; }
void uniform_object_bind(uint64_t, const UniformObject*, uint64_t, ShaderStage, int32_t, uint64_t, uint64_t) { hr::drawer("uniform_object_bind"); }
// (the bind names the instance: the stand-in object's member address is element · 0x100, see set_draws_run)
void command_bind_uniform_buffer(uint64_t, ShaderStage stage, int32_t slot, uint64_t address, uint64_t size) {
    if (hr::g_compute_binds) return hr::g_compute_binds->bind(false, (int32_t)stage, slot, address, size);
    hr::DrawerRecorder& d = hr::drawer("command_bind_uniform_buffer");
    const auto it = d.instance_of.find({d.object, (uint32_t)(address >> 8)});
    if (it == d.instance_of.end()) throw hr::Unreached{"command_bind_uniform_buffer (an element of no instance of the set)"};
    d.current = it->second, d.have_current = true;
}
void command_bind_storage_buffer(uint64_t, ShaderStage stage, int32_t slot, uint64_t address, uint64_t size) {
    if (hr::g_compute_binds) return hr::g_compute_binds->bind(true, (int32_t)stage, slot, address, size);
    hr::drawer("command_bind_storage_buffer");
}
// (also the render job record's: draw_occlusion_gated's conditional render, NVN state only)
void command_set_render_enable(uint64_t, uint32_t) {
    if (!hr::g_drawer && hr::job_hooks::active()) return;
    hr::drawer("command_set_render_enable");
}
void command_set_render_enable_conditional(uint64_t, uint32_t, uint64_t) {
    if (!hr::g_drawer && hr::job_hooks::active()) return;
    hr::drawer("command_set_render_enable_conditional");
}
const PassViewCamera* pass_view_camera(const RenderPass*, uint32_t view_index) {
    hr::DrawerRecorder& d = hr::drawer("pass_view_camera");
    if (view_index != d.camera_view) throw hr::Unreached{"pass_view_camera (a view other than the job's)"};
    return &d.camera;
}
void stored_list_draw_indirect(const void*, const JobHolder*, uint8_t, uint32_t) { hr::drawer("stored_list_draw_indirect").draw(-1); }
void stored_list_primitive_restart(const void*, const JobHolder*, uint32_t) { hr::drawer("stored_list_primitive_restart"); }
// (render/job_record.h's, as the drawers and the render jobs (hr/job_record_port.cpp, while one runs) call them)
// (draw_material_bind 0x8008fc00: in a render job its program choice, draw_material_bind_entry; the drawers take a
// program whose instance location binds nothing)
uint32_t draw_material_bind(DrawContext* ctx, const ShapeItem* item, uint32_t) {
    if (!hr::g_drawer && hr::job_hooks::active()) return hr::job_hooks::material_bind(*ctx, *item);
    hr::DrawerRecorder& d = hr::drawer("draw_material_bind");
    static_cast<InstanceDrawContext*>(ctx)->bound_program = &d.program;
    return 1;
}
uint32_t model_blocks_per_view(const DrawModel* model) {
    if (!hr::g_drawer && hr::job_hooks::active()) hr::job_hooks::unreached("model_blocks_per_view (a model's own block count [[M]+0x1e8])");
    hr::drawer("model_blocks_per_view");
    return model->blocks_per_view;
}
uint32_t occl_gating_a(const void*, const JobHolder*, uint8_t, uint32_t) {
    if (!hr::g_drawer && hr::job_hooks::active()) hr::job_hooks::unreached("occl_gating_a (the occlusion gate A)");
    hr::drawer("occl_gating_a");
    return 1;
}
void command_call_list(uint64_t, const uint64_t* list) {
    if (!hr::g_drawer && hr::job_hooks::active()) return hr::job_hooks::call_list(list);
    hr::DrawerRecorder& d = hr::drawer("command_call_list");
    const auto* p = reinterpret_cast<const uint8_t*>(list) - offsetof(LodDrawList, command_list);
    const auto* base = reinterpret_cast<const uint8_t*>(d.lists);
    if (!d.lists || p < base || p >= base + sizeof(LodDrawList) * d.list_count || (p - base) % sizeof(LodDrawList))
        throw hr::Unreached{"command_call_list (another list than the item's LOD lists)"};
    d.draw((int)((p - base) / sizeof(LodDrawList)));
}
// (the command writes: hr's to make; no-ops here)
void command_set_geometry_mode(uint64_t, uint8_t) {
    if (!hr::g_drawer && hr::job_hooks::active()) return;
    hr::drawer("command_set_geometry_mode");
}
void command_draw_mesh_tasks(uint64_t, uint32_t, uint32_t) {
    if (!hr::g_drawer && hr::job_hooks::active()) return hr::job_hooks::mesh_tasks();
    hr::drawer("command_draw_mesh_tasks").draw(-1);
}
void command_reset_counter(uint64_t) {
    if (!hr::g_drawer && hr::job_hooks::active()) return;
    hr::drawer("command_reset_counter");
}
void command_report_counter(uint64_t, uint64_t) {
    if (!hr::g_drawer && hr::job_hooks::active()) return;
    hr::drawer("command_report_counter");
}
uint64_t block_buffer_gpu_address(const uint64_t*) {
    if (!hr::g_drawer && hr::job_hooks::active()) return 0;
    hr::drawer("block_buffer_gpu_address");
    return 0;
}
}  // namespace hr::port::render

namespace hr::port {
// (the job context setup's core index: hr records on one core, 0)
uint64_t hook_os_get_tls_value(uint32_t) { return 0; }
int32_t hook_os_get_current_core_number() { return 0; }
}  // namespace hr::port

namespace hr {

namespace pr = port::render;
namespace pb = port::block;
namespace block = port::block;

namespace {

/// The model class record (GuestTag::kModelClass) of one model
struct ModelClass {
    uint64_t slot[7] = {};   // vtable +0x0, +0x68, +0x190, +0x1e8, +0x1f0, +0x2a0, +0x2e8
    uint64_t def[7] = {};    // [g_84ca3148], [g_84ca3158], [g_84ca3100], [g_84ca3010], [g_84cb5d20], [g_84cd98e8], [g_84cd98e0]
    uint64_t sink[2] = {};   // the event sink's +0x0 (invoke), +0x10 (has listeners)
    uint8_t guard = 0;       // b[g_84ca3058]
    uint64_t cast_type = 0;  // the static g_84e41c70's value (its GOT slot 0x84ca3050; as held, a host pointer)
    uint64_t cube_cull = 0;  // vtable +0x258 (word 19, when the record has it)
    bool has_cube_cull = false;
};

/// The counts over the calls
struct Tally {
    size_t calls = 0, run = 0, rebuilt = 0, units = 0, equal = 0, shapes = 0, shapes_equal = 0, logged = 0;
    size_t units_rebuilt = 0, equal_rebuilt = 0;
    size_t rebuild_set = 0;   // (models whose b[[m+0x38]+0x21] has kRebuild at entry, run or left out)
    std::map<std::string, int> left;
    std::map<uint32_t, int> index;   // (the view loop's table entry per run: (index << 8) | view count, instance set bit 16)
};

/// One call's host objects (they point into each other: kept in place)
struct CallObjects {
    pr::ModelVtable vt;
    pr::EventSinkVtable sink;
    pr::Model model;
    pr::ShapePassBits bits;
    std::vector<uint8_t> caches;
    pr::ModelViewFlags view_flags;
    std::array<float, 4> sphere{};
    pr::AnimController anim;
    pr::InstanceSet set;
    std::vector<pr::SetInstance> insts;
    std::vector<pr::SetInstance*> inst_ptrs;
    std::vector<std::array<float, 4>> inst_spheres;
    pr::CullContext ctx;
    pr::FirstView view;
    pr::EntryGlobals g;
    pr::EntryFrame fr;
    // (the pass bits' material set and unit)
    gsys::PassMaterialSet mset;
    std::vector<gsys::MaterialSetEntry> mats;
    std::vector<gsys::MaterialViewEntry> views;
    gsys::PassUnit unit;
    std::vector<gsys::PassShape> shapes;
    std::vector<gsys::PassShape*> shape_ptrs;
    std::vector<uint16_t> shape_index;   // (h[SI+0x18] per shape item)
    std::deque<gsys::PassUnit> other_units;
    std::deque<gsys::PassMaterialSet> other_sets;
    std::deque<std::vector<uint8_t>> other_caches;
    // (the view parameter chains)
    std::vector<gsys::Material> vmats;
    std::deque<gsys::MaterialShading> vshadings;
    std::deque<gsys::ShadingParamCache> vcaches;
    std::deque<std::vector<gsys::MaterialParamRecord>> vrecords;
    std::deque<gsys::MaterialParamTable> vtables;
    std::deque<const gsys::MaterialParamTable*> vtable_ptrs;
    std::deque<std::vector<uint8_t>> vvalues;
};

/// A missing input: the unit is left out with this reason
struct Missing {
    std::string what;
};

template <typename T> T need(const GuestObjects& go, uint64_t a, const char* what) {
    T v{};
    if (!go.read(a, &v, sizeof v)) throw Missing{what};
    return v;
}

/// The view parameter chain of material k (f_80d12740: [M] +0x10 / +0x88, the record, the value); a -1 record needs
/// only the cache
void build_view_param(const GuestObjects& go, uint64_t M, gsys::Material& vm, CallObjects& o) {
    const uint64_t sh = need<uint64_t>(go, M, "a material's shading [M] (the view parameter chain, tag 50)");
    const uint64_t pc = need<uint64_t>(go, sh + 0x88, "the shading's +0x88 (tag 50)");
    gsys::ShadingParamCache& c = o.vcaches.emplace_back();
    c.viewParam = need<int16_t>(go, pc + 0xc, "the shading's parameter cache +0xc (tag 50)");
    gsys::MaterialShading& s = o.vshadings.emplace_back();
    s.pParams = &c;
    vm.pShading = &s;
    if (c.viewParam == -1) return;
    const uint64_t tp = need<uint64_t>(go, sh + 0x10, "the shading's +0x10 (tag 50)");
    const uint64_t T = need<uint64_t>(go, tp, "the parameter table pointer (tag 50)");
    const uint64_t recs = need<uint64_t>(go, T + 0x20, "the parameter table's records (tag 50)");
    const uint64_t ra = recs + 0x18ll * c.viewParam;
    std::vector<gsys::MaterialParamRecord>& rv = o.vrecords.emplace_back((size_t)(uint16_t)c.viewParam + 1);
    gsys::MaterialParamRecord& r = rv[(size_t)(uint16_t)c.viewParam];
    r.converter = need<uint64_t>(go, ra, "the view parameter's record (tag 50)");
    r.valueOffset = need<uint16_t>(go, ra + 0x10, "the view parameter's record (tag 50)");
    r.type = need<uint8_t>(go, ra + 0x12, "the view parameter's record (tag 50)");
    if (c.viewParam < 0) throw Missing{"a negative view parameter index"};
    gsys::MaterialParamTable& t = o.vtables.emplace_back();
    t.pRecords = rv.data();
    o.vtable_ptrs.push_back(&t);
    s.ppTable = &o.vtable_ptrs.back();
    const uint64_t vals = need<uint64_t>(go, M + 0x48, "a material's value store [M+0x48] (tag 50)");
    std::vector<uint8_t>& v = o.vvalues.emplace_back((size_t)r.valueOffset + 0x30, 0);
    if (!go.read(vals + r.valueOffset, v.data() + r.valueOffset, 0x30)) throw Missing{"the view parameter's value (tag 50)"};
    vm.pValues = v.data();
}

/// The objects of call `c` (model m) from the guest ranges, into o
void build(const GuestObjects& go, uint64_t m, uint64_t views, uint64_t ctx, const ModelClass& cls, CallObjects& o) {
    std::array<uint8_t, 0x300> mb{};
    if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
    auto u16 = [&](size_t off) { uint16_t v; std::memcpy(&v, &mb[off], 2); return v; };
    auto u32 = [&](size_t off) { uint32_t v; std::memcpy(&v, &mb[off], 4); return v; };
    auto u64 = [&](size_t off) { uint64_t v; std::memcpy(&v, &mb[off], 8); return v; };
    // (the vtable slots and the defaults)
    o.vt.cast = cls.slot[0], o.vt.instance_set_scale = cls.slot[1], o.vt.shape_def_get = cls.slot[4];
    o.vt.anim_step = cls.slot[5], o.vt.shape_spheres_update = cls.slot[6];
    o.sink.invoke = cls.sink[0], o.sink.has_listeners = cls.sink[1];
    o.g.default_anim_step = cls.def[0], o.g.default_shape_spheres_update = cls.def[1], o.g.default_shape_def_get = cls.def[2];
    o.g.default_cast = cls.def[3], o.g.default_has_listeners = cls.def[4], o.g.default_event_invoke = cls.def[5];
    o.g.default_listener_function = cls.def[6];
    o.g.cast_type_guard = cls.guard, o.g.cast_type = cls.cast_type, o.g.cast_type_address = 0x84ca3050;
    pr::Model& M = o.model;
    M.vtable = &o.vt;
    M.view_mask = u32(0x8), M.cull_flags = u16(0x10), M.state = u16(0x12), M.cycle = u16(0x14), M.frame_flags = mb[0x16];
    M.shape_count = u16(0x24);
    M.event_sink = &o.sink;
    M.listener_object = u64(0x98), M.listener_function = u64(0xa0), M.listener_adjust = u64(0xa8);
    std::memcpy(M.sphere_storage, &mb[0x68], 16);
    std::memcpy(M.offset, &mb[0x2d0], 12);
    M.placement_flags = u16(0x2fc);
    // (the sphere: its storage +0x68 or its own range (tag 9))
    const uint64_t sp = u64(0x60);
    if (sp == m + 0x68) M.sphere = M.sphere_storage;
    else if (sp) {
        if (!go.read(sp, o.sphere.data(), 16)) throw Missing{"the model sphere [m+0x60] (tag 9)"};
        M.sphere = o.sphere.data();
    }
    // (the per-view flags +0x50: prepare writes +0x12 only)
    if (u64(0x50)) M.view_flags = &o.view_flags;
    // (the animation controller +0x168: the default step's gate; its item lists are not adapted)
    if (const uint64_t a = u64(0x168)) {
        o.anim.owner = nullptr;
        o.anim.list0_count = need<int32_t>(go, a + 0x10, "the animation controller [m+0x168] (tag 50)");
        o.anim.list1_count = need<int32_t>(go, a + 0x20, "the animation controller (tag 50)");
        o.anim.list2_count = need<int32_t>(go, a + 0x30, "the animation controller (tag 50)");
        o.anim.rate = need<float>(go, a + 0x40, "the animation controller (tag 50)");
        o.anim.flags = need<uint8_t>(go, a + 0x44, "the animation controller (tag 50)");
        const uint8_t f = o.anim.flags;
        const bool steps = (f >> pr::AnimFlag::kEnabledBit & 1) &&
                           ((!(f >> pr::AnimFlag::kSkipList0Bit & 1) && o.anim.list0_count >= 1) ||
                            (!(f >> pr::AnimFlag::kSkipList1Bit & 1) && o.anim.list1_count >= 1) ||
                            (!(f >> pr::AnimFlag::kSkipList2Bit & 1) && o.anim.list2_count >= 1));
        if (steps && M.vtable->anim_step == o.g.default_anim_step) throw Unreached{"the animation item lists (anim_list_step's items)"};
        M.anim = &o.anim;
    }
    // (the shape spheres' update: its shape worlds are not adapted)
    if ((M.state >> pr::ModelState::kSpheresDirtyBit & 1) && M.sphere == M.sphere_storage &&
        M.vtable->shape_spheres_update == o.g.default_shape_spheres_update)
        throw Unreached{"the shape spheres' update (update_shape_spheres' shape worlds)"};
    // (the instance set +0x48)
    if (const uint64_t X = u64(0x48)) {
        std::array<uint8_t, 0xa0> xb{};
        if (!go.read(X, xb.data(), xb.size())) throw Missing{"the instance set [m+0x48] (tag 5)"};
        pr::InstanceSet& S = o.set;
        uint64_t xm, arr;
        std::memcpy(&xm, &xb[0x08], 8), std::memcpy(&arr, &xb[0x10], 8);
        std::memcpy(&S.instance_count, &xb[0x22], 2), std::memcpy(&S.live_end, &xb[0x24], 2);
        std::memcpy(&S.live_end_next, &xb[0x26], 2), std::memcpy(&S.live_count, &xb[0x28], 2);
        std::memcpy(S.rows, &xb[0x40], 48);
        S.flags = xb[0x70];
        std::memcpy(S.box_min, &xb[0x74], 12), std::memcpy(S.box_max, &xb[0x80], 12), std::memcpy(S.sphere, &xb[0x8c], 16);
        if (xm != m) throw Missing{"an instance set of another model"};
        S.model = &M;
        if (!(S.flags >> pr::InstanceSetFlag::kDoneBit & 1)) {
            const uint32_t n = S.instance_count;
            o.insts.resize(n), o.inst_ptrs.resize(n), o.inst_spheres.resize(n);
            for (uint32_t i = 0; i < n; i++) {
                const uint64_t I = need<uint64_t>(go, arr + 8ull * i, "the instance pointers (tag 6)");
                std::array<uint8_t, 0xa0> ib{};
                if (!go.read(I, ib.data(), ib.size())) throw Missing{"an instance (tag 7)"};
                pr::SetInstance& si = o.insts[i];
                std::memcpy(&si.dirty_mask, &ib[0x78], 8), std::memcpy(&si.buffer_index, &ib[0x84], 2);
                std::memcpy(&si.flags, &ib[0x86], 2), std::memcpy(&si.slot_state, &ib[0x88], 2);
                uint64_t ws;
                std::memcpy(&ws, &ib[0x28], 8);
                if (!go.read(ws, o.inst_spheres[i].data(), 16)) throw Missing{"an instance's world sphere [I+0x28]"};
                si.world_sphere = o.inst_spheres[i].data();
                const bool live = si.flags >> pr::SetInstanceFlag::kLiveBit & 1;
                const bool rebuild = (si.flags >> pr::SetInstanceFlag::kWorldDirtyBit & 1) || (S.flags & pr::InstanceSetFlag::kRebuildAll);
                if (live && !rebuild && (si.flags & pr::SetInstanceFlag::kSlotCopy))
                    throw Unreached{"an instance's slot copy (the instance buffers and member layout)"};
                o.inst_ptrs[i] = &si;
            }
            S.instances = o.inst_ptrs.data();
        }
        M.instance_set = &S;
    }
    // (the context: +0x3b2c, +0x3b40; the first view's +2)
    o.ctx.view_mask = need<uint32_t>(go, ctx + 0x3b2c, "the context +0x3b2c (tag 17)");
    o.ctx.time_step = need<float>(go, ctx + 0x3b40, "the context +0x3b40 (tag 17)");
    o.view.flags = need<uint8_t>(go, views + 2, "the first view (tag 15)");

    // (the pass bits P = [m+0x38] and their material set: the same object)
    const uint64_t P = u64(0x38);
    std::array<uint8_t, 0x40> pb{};
    if (!P || !go.read(P, pb.data(), pb.size())) throw Missing{"the pass bits [m+0x38] (tag 3)"};
    uint64_t ca, ma, va;
    std::memcpy(&ca, &pb[0x00], 8), std::memcpy(&ma, &pb[0x08], 8), std::memcpy(&va, &pb[0x10], 8);
    pr::ShapePassBits& R = o.bits;
    std::memcpy(&R.queues_used, &pb[0x18], 4);
    R.view_cache_count = pb[0x20], R.flags = pb[0x21];
    std::memcpy(&R.view_flags, &pb[0x2c], 4);
    o.caches.assign((size_t)R.view_cache_count * pr::kViewCacheSize, 0);
    if (!o.caches.empty() && !go.read(ca, o.caches.data(), o.caches.size())) throw Missing{"the view caches [P] (tag 14)"};
    R.view_caches = o.caches.data();
    M.pass_bits = &R;
    gsys::PassMaterialSet& S = o.mset;
    std::memcpy(&S.unk18, &pb[0x18], 4), std::memcpy(&S.materialCount, &pb[0x1c], 2);
    S.viewCount = pb[0x20], S.flags = pb[0x21];
    std::memcpy(&S.summary, &pb[0x24], 4), std::memcpy(&S.passFlagsAny, &pb[0x2a], 2), std::memcpy(&S.cullBits, &pb[0x2c], 4);
    S.cascadeMaskAny = pb[0x30];
    S.pViewCaches = o.caches.data();
    const size_t nm = S.materialCount, vc = S.viewCount;
    o.mats.resize(nm), o.views.resize(nm * vc);
    for (size_t k = 0; k < nm; k++) {
        uint8_t e[0x14];
        if (!go.read(ma + 0x14 * k, e, sizeof e)) throw Missing{"the materials [P+8] (tag 19)"};
        gsys::MaterialSetEntry& me = o.mats[k];
        std::memcpy(&me.state, e, 4), std::memcpy(&me.flags, e + 4, 4), std::memcpy(&me.passBits, e + 8, 4);
        std::memcpy(&me.passFlags, e + 0xe, 2);
        me.stateClass = e[0x10], me.cascadeMask = e[0x12];
    }
    for (size_t i = 0; i < o.views.size(); i++) {
        uint8_t e[0xc];
        if (!go.read(va + 0xc * i, e, sizeof e)) throw Missing{"the view entries [P+0x10] (tag 20)"};
        gsys::MaterialViewEntry& ve = o.views[i];
        std::memcpy(&ve.flags, e, 4), ve.drawFlags = e[4], ve.castBits = e[5], std::memcpy(&ve.passBits, e + 8, 4);
    }
    S.pMaterials = o.mats.data(), S.pViews = o.views.data();

    // (the unit as the pass bits read it: the vfuncs, the materials' view parameters, the shape items)
    constexpr uint64_t kUnitViewParamDefault = 0x80d12740ull;
    constexpr uint64_t kUnitShapeCountDefault = 0x80517330ull;
    constexpr uint64_t kUnitShapeGetDefault = 0x80517340ull;
    gsys::PassUnit& U = o.unit;
    U.pMaterialSet = &S;
    if (cls.slot[3] != kUnitShapeCountDefault || cls.slot[4] != kUnitShapeGetDefault)
    {
        static thread_local char why[160];
        std::snprintf(why, sizeof why, "a unit shape count / getter vfunc not the default (+0x1e8 %#llx / +0x1f0 %#llx; default [g_84ca3100] %#llx)",
                      (unsigned long long)cls.slot[3], (unsigned long long)cls.slot[4], (unsigned long long)cls.def[2]);
        throw Unreached{why};
    }
    const bool rebuild = R.flags & pr::ShapePassFlag::kRebuild;
    const bool any_material = [&] {
        for (const gsys::MaterialSetEntry& me : o.mats)
            if (me.flags & gsys::MaterialFlag::Rebuild) return true;
        return false;
    }();
    if (rebuild && any_material) {
        if (cls.slot[2] != kUnitViewParamDefault) throw Unreached{"the pass bits' unit vfuncs (+0x190 / +0x1e8 / +0x1f0)"};
        const uint64_t mp = u64(0x110), mv = u64(0x108);
        o.vmats.resize(nm);
        for (size_t k = 0; k < nm; k++) {
            if (!(o.mats[k].flags & gsys::MaterialFlag::Rebuild)) continue;
            const uint64_t Mk = mp ? need<uint64_t>(go, mp + 8 * k, "the material pointers [m+0x110] (tag 50)") : mv + 0x80 * k;
            build_view_param(go, Mk, o.vmats[k], o);
        }
        U.pMaterials = o.vmats.data();   // (indexed as the engine's [m+0x108] array; the pointers' path reads the same entries)
    }
    const size_t ns = u16(0xf4);
    U.shapeCount = (uint16_t)ns;
    const uint64_t items = u64(0x158);
    o.shapes.resize(ns), o.shape_ptrs.resize(ns), o.shape_index.resize(ns);
    for (size_t i = 0; i < ns; i++) {
        const uint64_t SI = need<uint64_t>(go, items + 8 * i, "the shape item pointers [m+0x158] (tag 11)");
        if (!SI) {
            o.shape_ptrs[i] = nullptr, o.shape_index[i] = 0xffff;
            continue;
        }
        std::array<uint8_t, 0x90> sb{};
        if (!go.read(SI, sb.data(), sb.size())) throw Missing{"a shape item (tag 12)"};
        gsys::PassShape& s = o.shapes[i];
        uint64_t su;
        std::memcpy(&su, &sb[0x08], 8), std::memcpy(&s.record, &sb[0x18], 2), std::memcpy(&s.material, &sb[0x1a], 2);
        std::memcpy(&s.flags, &sb[0x22], 2);
        o.shape_index[i] = s.record;
        if (su == m) s.pUnit = &U;
        else if (su) {   // (another unit's: its view caches get the rebuild mark)
            gsys::PassUnit& ou = o.other_units.emplace_back();
            const uint64_t OP = need<uint64_t>(go, su + 0x38, "a shape item's other unit (tag 2)");
            if (OP) {
                gsys::PassMaterialSet& os = o.other_sets.emplace_back();
                os.viewCount = need<uint8_t>(go, OP + 0x20, "the other unit's material set (tag 3)");
                std::vector<uint8_t>& oc = o.other_caches.emplace_back((size_t)os.viewCount * gsys::ViewCacheStride, 0);
                os.pViewCaches = oc.data();
                ou.pMaterialSet = &os;
            }
            s.pUnit = &ou;
        }
        o.shape_ptrs[i] = &s;
    }
    U.ppShapes = o.shape_ptrs.data();
}


namespace pc = port::cull;
namespace pl = port::lod;

/// (b2) The view loop's host objects of one call (they point into each other: kept in place)
struct ViewsObjects {
    std::deque<pc::ViewCamera> cams;
    std::map<uint64_t, const pc::ViewCamera*> cam_of;   // (guest address -> host camera)
    std::deque<std::array<const pc::ViewCamera*, 28>> cam_ptrs;
    std::vector<pc::CullView> views;
    pc::ModelCullParams params;
    std::deque<std::array<uint8_t, 0x100>> lod_bytes;
    std::vector<pc::ModelLodBlock> blocks;
    std::deque<uint8_t> forced_lods;
    pc::NearViewBits near;
    std::array<float, 4> sphere{};
    pc::ViewsInstanceSet X;
    pl::LodOwnerVtable svt;
    pl::SceneLodSettings S;
    pl::SceneParams sp;
    port::param::ParamNode node;
    pl::ModelLodParams Q;
    pl::ModelUnitParams up;
    pl::ModelUnit unit;
    pc::ViewsModel vm;
    std::vector<pc::QueryObject> items;
    std::vector<pc::ReadbackRecord> rb;
    std::deque<pc::ReadbackQueue> rq;
    std::deque<std::vector<pc::ReadbackEntry>> rq_entries;
    pc::CascadeSet cset;
    std::vector<pc::CascadePlanes> cplanes;
    std::array<float, 32> skip{};
    pc::CullCalc k;
    std::vector<pc::ViewCullRecord> recs;
    ViewsHooks hooks;
    // (the instance set's per-view cull: cull_instances_view_call's objects)
    std::deque<InstanceHost> ihosts;
    std::vector<pc::Instance*> iptrs;
    pc::InstanceSet iset;
    std::vector<pc::VisibleList> vlists;
    std::vector<uint8_t> itables;   // the LOD tables [m+0x40], 0x100 per view index
    pc::CameraIndexParams cip;
    pc::InstanceCullModel icm;
    pc::ReadbackSet rset;
    std::vector<pc::VisibleEntry> ventries;   // (hr's own arena of visible entries)
    std::vector<pc::ArenaSlot> arena;        // (hr's own arena slots)
    pc::GpuMemoryPool host_pool;             // (a buffer's pool stand-in: the flush hook returns no CPU-cached flag)
    pc::CullGlobals cg;
    const pc::ViewsGlobals* vg = nullptr;
};

/// The camera at guest address C (0x378 bytes, tag 16)
const pc::ViewCamera* camera(const GuestObjects& go, uint64_t C, ViewsObjects& o) {
    if (!C) return nullptr;
    if (const auto it = o.cam_of.find(C); it != o.cam_of.end()) return it->second;
    std::array<uint8_t, 0x378> b{};
    if (!go.read(C, b.data(), b.size())) throw Missing{"a view camera [V+0x18+8k] (tag 16)"};
    pc::ViewCamera& c = o.cams.emplace_back();
    std::memcpy(c.record.side_planes, &b[0x08], 0x40), std::memcpy(c.record.view_rows, &b[0xa8], 0x30);
    std::memcpy(&c.record.near_distance, &b[0x1c8], 4), std::memcpy(&c.record.inv_tan_half_fovy, &b[0x1e0], 4);
    std::memcpy(c.view_columns, &b[0x108], 0x40), std::memcpy(&c.fade_scale, &b[0x1e4], 4);
    std::memcpy(c.world_bounds.planes, &b[0x1f0], 0x60), std::memcpy(c.world_bounds.box_min, &b[0x250], 12);
    std::memcpy(c.world_bounds.box_max, &b[0x25c], 12);
    o.cam_of[C] = &c;
    return &c;
}

/// The view loop's objects of call (m, views, count, ctx) after prepare (o: its objects, as prepare left them)
std::map<uint32_t, PortCullResult> g_port_results;
std::map<uint64_t, PortInstanceResult> g_port_instances;
std::map<uint32_t, std::vector<PortShapeRecord>> g_port_lists;
std::map<uint32_t, std::map<uint16_t, PortRuns>> g_port_runs;
uint16_t g_view0_word = 0;   // (cull_port_view0_word)
bool g_view0_word_set = false;
struct Tally3 {
    size_t run = 0, records = 0;
    std::map<std::string, int> left;
};

/// (b3) The guest code addresses region E2 compares with (record tag 53 per item vtable, tag 54 the defaults; guest
/// addresses as the patch translates them)
struct ItemClass {
    pr::ShapeListItemVtable vt;
};
bool e2_classes(const GuestObjects& go, std::map<uint64_t, ItemClass>& classes, pr::ShapeListGlobals& g) {
    classes.clear();
    for (const GuestObjects::Range* r : go.records(GuestTag::kItemClass)) {
        if (r->bytes.size() < 48) continue;
        uint64_t w[6];
        std::memcpy(w, r->bytes.data(), 48);
        ItemClass& c = classes[w[0]];
        c.vt.part_count = w[1], c.vt.part_box = w[2], c.vt.sphere = w[3], c.vt.lod_test = w[4], c.vt.pass_word = w[5];
    }
    for (const GuestObjects::Range* r : go.records(GuestTag::kShapeDefaults)) {
        if (r->bytes.size() < 48) continue;
        uint64_t w[6];
        std::memcpy(w, r->bytes.data(), 48);
        g.default_shape_at = w[0], g.default_part_count = w[1], g.default_sphere = w[2], g.default_pass_word = w[3];
        g.default_lod_test = w[4], g.default_sphere_test = w[5];
        return true;
    }
    return false;
}

/// (b3) Region E2's objects for one model
struct ListObjects {
    pr::ShapeListModel model;
    std::vector<uint16_t> indices;
    pr::ShapeListParams params;
    std::vector<pr::ShapeViewCache> caches;
    std::deque<std::vector<pr::ShapeListRecord>> rec_store;
    std::deque<std::vector<pr::ShapeListRecord*>> queue_store;
    std::vector<pr::ShapeListMaterial> mats;
    std::vector<pr::MaterialViewVariant> variants;
    pr::ItemMaterials item_mats;
    pr::ShapeListItemModel item_model;
    std::array<float, 4> model_sphere{};
    std::vector<pr::ShapeCullEntry> entries;
    std::deque<std::array<float, 5>> entry_spheres;
    std::map<uint64_t, pr::ShapeFshp> fshps;
    std::deque<std::vector<pr::ShapeLodMesh>> meshes;
    std::deque<std::vector<pr::MeshSubmesh>> submeshes;
    std::deque<std::vector<pc::CullBox>> boxes;
    std::deque<std::vector<pr::SubmeshRange>> run_lists;
    std::map<uint16_t, std::vector<pr::ItemSubmeshRuns*>> runs_of;   // (shape entry -> the run lists built, by view)
    std::deque<pc::CullVolume> volumes;
    ViewOccluder occluder;
    std::deque<pr::ItemSlots> slots;
    std::deque<std::vector<pr::ItemSubmeshRuns>> runs;
    std::deque<pr::ShapeListItem> items;
    std::vector<pr::ShapeListItem*> item_ptrs;      // by shape item index ([m+0x158])
    std::map<uint64_t, uint16_t> item_index;        // guest SI -> index
    std::map<uint64_t, pr::ShapeListItem*> item_at; // guest SI -> host
    std::deque<pr::ShapeListCamera> cams;
    std::deque<pr::ShapeListView> views;
    std::deque<std::vector<pr::ShapeListRecord*>> list_store;
    std::vector<pr::ShapeViewRecord> vrs;
    pr::ShapeListInstanceSet iset;
    std::deque<pr::ShapeListInstance> insts;
    std::vector<const pr::ShapeListInstance*> inst_ptrs;
    pr::PushList push;
    std::vector<const void*> push_entries;
    std::vector<pc::ShadowCascadePlanes> cplanes;
    pc::SunShadow F;
    pr::ShapeListContext ctx;
    std::vector<pr::ShapeListModelView> model_views;   // ([m+0x40] + 0x100 v +0x60 by view index: the queue build's)
};

/// The models' region E2 objects of the present, kept for the draw queues' build (cull_port_record)
std::vector<std::unique_ptr<ListObjects>> g_list_objects;
/// (cull_port_item: E2's host items and their objects, registered when a model's E2 run completed)
struct ItemRef {
    uint64_t guest_item = 0, guest_model = 0;
    uint32_t inst = 0, view_count = 0;
    const ListObjects* lists = nullptr;
};
std::map<const pr::ShapeListItem*, ItemRef> g_item_refs;
uint64_t g_main_occluder = 0;
std::map<uint64_t, pr::ShapeListRecord*> g_kept_records;   // (a kept record's guest address -> its host copy)
struct CacheRecords {
    pr::ShapeListRecord* host = nullptr;
    size_t capacity = 0;
};
std::map<uint64_t, CacheRecords> g_cache_records;           // (a view cache's records [C+0] -> the host array)

/// The fshp at A (+0x18 the LOD meshes 0x38 each, +0x5b the LOD count)
const pr::ShapeFshp* e2_fshp(const GuestObjects& go, uint64_t A, ListObjects& L) {
    if (!A) return nullptr;
    if (const auto it = L.fshps.find(A); it != L.fshps.end()) return &it->second;
    pr::ShapeFshp& f = L.fshps[A];
    f.lod_count = need<uint8_t>(go, A + 0x5b, "an fshp +0x5b ([[SI+0x68]+8] / [entry+0])");
    const uint64_t M = need<uint64_t>(go, A + 0x18, "an fshp +0x18");
    std::vector<pr::ShapeLodMesh>& ms = L.meshes.emplace_back(f.lod_count);
    for (uint32_t l = 0; l < f.lod_count; l++) {
        ms[l].submesh_count = need<uint16_t>(go, M + 0x38ull * l + 0x34, "an fshp's LOD meshes [F+0x18] 0x38 each");
        // (its submeshes [mesh+0], 8 x count: read by the run list only; null when not handed over)
        const uint64_t SM = need<uint64_t>(go, M + 0x38ull * l, "an fshp's LOD meshes [F+0x18] 0x38 each");
        std::vector<pr::MeshSubmesh>& sv = L.submeshes.emplace_back(ms[l].submesh_count);
        if (SM && go.read(SM, sv.data(), 8ull * sv.size())) ms[l].submeshes = sv.data();
    }
    f.lod_meshes = ms.data();
    return &f;
}

struct Tally3;
void set_draws_run(const GuestObjects& go, const SceneInputs& scene, uint64_t m, const std::array<uint8_t, 0x300>& mb, ListObjects& L,
                   ViewsObjects& v, uint32_t inst);

/// (b3) cull_cpu_shapes region E2 on the port for the model m after the view loop (its records v.recs)
void e2_run(const GuestObjects& go, const SceneInputs& scene, uint64_t m, uint64_t views, const CallObjects& o, ViewsObjects& v,
            const std::map<uint64_t, ItemClass>& classes, const pr::ShapeListGlobals& g, uint32_t inst, Tally3& t) {
    auto L = std::make_unique<ListObjects>();
    std::array<uint8_t, 0x300> mb{};
    if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
    auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
    pr::ShapeListModel& M = L->model;
    M.shape_at = g.default_shape_at;   // (region A left the models with another getter out: its default)
    std::memcpy(&M.shape_count, &mb[0x24], 2);
    const uint64_t IX = u64(0x30);
    L->indices.resize(M.shape_count);
    for (uint32_t k = 0; k < M.shape_count; k++) L->indices[k] = need<uint16_t>(go, IX + 2ull * k, "the shape indices [m+0x30] (h[m+0x24] u16)");
    M.shape_indices = L->indices.data();
    // (the params P = [m+0x38]: the view caches, materials, variants as prepare left them)
    const uint64_t P = u64(0x38);
    std::array<uint8_t, 0x40> pb{};
    if (!go.read(P, pb.data(), pb.size())) throw Missing{"the pass bits [m+0x38] (tag 3)"};
    pr::ShapeListParams& D = L->params;
    uint64_t ca, ma;
    std::memcpy(&ca, &pb[0], 8), std::memcpy(&ma, &pb[8], 8);
    D.variant_count = pb[0x20], D.camera = pb[0x22], D.queues_used = o.bits.queues_used;
    const uint32_t nm = (uint32_t)o.mats.size();
    L->mats.resize(nm);
    for (uint32_t k = 0; k < nm; k++) {
        std::array<uint8_t, 0x14> b{};
        if (!go.read(ma + 0x14ull * k, b.data(), b.size())) throw Missing{"a material [P+8] (tag 19)"};
        std::memcpy(&L->mats[k].flags, &b[0], 4), L->mats[k].state_class = b[0x10], L->mats[k].view_mask = b[0x11];
        std::memcpy(&L->mats[k].group_id, &b[0xc], 2);
    }
    if (o.mset.viewCount != D.variant_count) throw Unreached{"the set's view count differs from b[P+0x20]"};
    L->variants.resize(o.views.size());
    for (size_t i = 0; i < o.views.size(); i++)
        L->variants[i].flags = o.views[i].drawFlags, L->variants[i].shadow_mask = o.views[i].castBits, L->variants[i].camera_mask = o.views[i].passBits;
    D.materials = L->mats.data(), D.variants = L->variants.data();
    M.params = &D;
    // (the items [m+0x158][idx])
    const uint64_t SIs = u64(0x158);
    L->item_mats.materials = L->mats.data();
    L->item_model.params = &L->item_mats;
    const uint64_t SP = u64(0x60);
    L->item_model.sphere_inline = SP == m + 0x68;
    if (!L->item_model.sphere_inline) {
        if (!go.read(SP, L->model_sphere.data(), 16)) throw Missing{"the model sphere [m+0x60] (tag 9)"};
        L->item_model.sphere = L->model_sphere.data();
    }
    // (the model's view words [m+0x40] + 0x100 v + 0x60, as at the draw queues' build (record tag 69); 0 where not
    // handed over)
    L->model_views.assign(64, pr::ShapeListModelView{});
    if (const uint64_t MV = u64(0x40))
        for (uint32_t w = 0; w < 64; w++) go.read(MV + 0x100ull * w + 0x60, &L->model_views[w].unk_60, 4, GuestTag::kQueueObj);
    L->item_model.views = L->model_views.data();
    const uint64_t EN = u64(0x100);
    uint32_t nvi = 0;
    for (const pc::ViewCullRecord& r : v.recs) {
        if (!r.view) break;
        nvi = std::max<uint32_t>(nvi, r.view->view_index + 1u);
    }
    uint16_t max_idx = 0;
    for (uint16_t ix : L->indices) max_idx = std::max(max_idx, ix);
    L->item_ptrs.assign(M.shape_count ? max_idx + 1u : 0u, nullptr);
    bool no_class = false;
    for (uint16_t ix : L->indices) {
        if (L->item_ptrs[ix]) continue;
        const uint64_t SI = need<uint64_t>(go, SIs + 8ull * ix, "the shape item pointers [m+0x158] (tag 11)");
        std::array<uint8_t, 0x90> b{};
        if (!SI || !go.read(SI, b.data(), b.size())) throw Missing{"a shape item (tag 12)"};
        auto b64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &b[off], 8); return x; };
        if (b64(0x08) != m) throw Unreached{"a shape item of another model ([SI+8] != m)"};
        const auto c = classes.find(b64(0));
        static const ItemClass kNoClass{};
        if (c == classes.end()) no_class = true;   // (thrown after the other inputs are read)
        pr::ShapeListItem& it = L->items.emplace_back();
        it.vtable = c == classes.end() ? &kNoClass.vt : &c->second.vt;
        it.model = &L->item_model;
        std::memcpy(&it.entry_index, &b[0x18], 2), std::memcpy(&it.material_index, &b[0x1a], 2), std::memcpy(&it.flags, &b[0x1e], 2);
        it.key_low = b[0x20], std::memcpy(&it.key_high, &b[0x22], 2), std::memcpy(&it.draw_flags, &b[0x54], 4);
        std::memcpy(&it.unk_10, &b[0x10], 4), std::memcpy(&it.unk_28, &b[0x28], 4);
        if (it.material_index >= nm) throw Unreached{"a shape item's material index past the set's"};
        // (its slots [SI+0x68]: the fshp +8, the pass words +0x38 + 0x40 k)
        const uint64_t SL = b64(0x68);
        pr::ItemSlots& sl = L->slots.emplace_back();
        if (SL) {
            std::array<uint8_t, 0x280> sb{};
            if (!go.read(SL, sb.data(), sb.size())) throw Missing{"a shape item's slots [SI+0x68] (tag 21)"};
            uint64_t fa;
            std::memcpy(&fa, &sb[8], 8);
            sl.fshp = e2_fshp(go, fa, *L);
            for (int k = 0; k < 10; k++) std::memcpy(&sl.pass_words[k], &sb[0x38 + 0x40 * k], 4);
        }
        it.slots = &sl;
        // (its submesh runs [SI+0x78], 0x18 per view index; a list [L+0] the engine has gets hr's own (the output))
        size_t runs_cap = 4097;   // (a run per submesh at most, and the end entry)
        if (sl.fshp) {
            runs_cap = 1;
            for (uint32_t l = 0; l < sl.fshp->lod_count; l++) runs_cap = std::max<size_t>(runs_cap, sl.fshp->lod_meshes[l].submesh_count + 1u);
        }
        if (const uint64_t RU = b64(0x78)) {
            std::vector<pr::ItemSubmeshRuns>& rs = L->runs.emplace_back(nvi);
            for (uint32_t w = 0; w < nvi; w++) {
                rs[w].lod = need<uint8_t>(go, RU + 0x18ull * w + 0x10, "a shape item's submesh runs [SI+0x78] (tag 22)");
                rs[w].flags = need<uint8_t>(go, RU + 0x18ull * w + 0x11, "a shape item's submesh runs [SI+0x78] (tag 22)");
                if ((rs[w].flags & 1) && (it.draw_flags & pr::ShapeItemFlag::kSubmeshRuns) == pr::ShapeItemFlag::kSubmeshRuns) {
                    if (need<uint64_t>(go, RU + 0x18ull * w, "a shape item's submesh runs [SI+0x78] (tag 22)"))
                        rs[w].runs = L->run_lists.emplace_back(runs_cap).data();
                    else
                        throw Unreached{"a shape item's run list with no list [L+0] (the direct draw)"};
                    L->runs_of[it.entry_index].resize(nvi, nullptr);
                    L->runs_of[it.entry_index][w] = &rs[w];
                }
            }
            it.submesh_runs = rs.data();
        }
        it.slot_object = reinterpret_cast<const void*>(b64(0x80));
        if (it.draw_flags & pr::ShapeItemFlag::kSlotAlloc) throw Unreached{"cull_geometry_slot_alloc (a shape item's geometry slot)"};
        L->item_ptrs[ix] = &it;
        L->item_index[SI] = ix;
        L->item_at[SI] = &it;
    }
    // (the shape entries [m+0x100] + 0x70 e the items name: the fshp +0, the world sphere [+0x38])
    uint32_t ne = 0;
    for (const pr::ShapeListItem& it : L->items) ne = std::max<uint32_t>(ne, it.entry_index + 1u);
    L->entries.resize(ne);
    for (const pr::ShapeListItem& it : L->items) {
        pr::ShapeCullEntry& e = L->entries[it.entry_index];
        if (e.world_sphere) continue;
        const uint64_t EA = EN + 0x70ull * it.entry_index;
        e.fshp = e2_fshp(go, need<uint64_t>(go, EA, "a shape entry [m+0x100] (tag 13)"), *L);
        const uint64_t WS = need<uint64_t>(go, EA + 0x38, "a shape entry [m+0x100] (tag 13)");
        std::array<float, 5>& ws = L->entry_spheres.emplace_back();
        if (!WS || !go.read(WS, ws.data(), 20)) throw Missing{"a shape entry's world sphere [E+0x38] (0x14 bytes)"};
        e.world_sphere = ws.data();
        if (L->runs_of.count(it.entry_index)) {   // (the run list's inputs: the submeshes and the world boxes [E+0x40])
            size_t nb = 0;
            for (uint32_t l = 0; e.fshp && l < e.fshp->lod_count; l++) {
                if (!e.fshp->lod_meshes[l].submeshes) throw Missing{"an fshp's LOD mesh submeshes [mesh+0] 8 x count (tag 56)"};
                nb += e.fshp->lod_meshes[l].submesh_count;
            }
            std::vector<pc::CullBox>& bx = L->boxes.emplace_back(nb);
            const uint64_t WB = need<uint64_t>(go, EA + 0x40, "a shape entry [m+0x100] (tag 13)");
            if (!e.fshp || !WB || !go.read(WB, bx.data(), 0x20ull * nb)) throw Missing{"a shape entry's world boxes [E+0x40] 0x20 per LOD submesh (tag 56)"};
            e.world_boxes = bx.data();
        }
    }
    L->item_model.shape_entries = L->entries.data();
    M.shapes = L->item_ptrs.data();
    // (the view caches [P+0] + 0x78 per view index: kept queues from the snapshot, rebuilt ones into host records)
    L->caches.resize(std::max<uint32_t>(D.variant_count, nvi));
    const size_t cap = 3ull * M.shape_count + 4;
    for (const pc::ViewCullRecord& r : v.recs) {
        if (!r.view) break;
        const uint32_t vi = r.view->view_index;
        const uint64_t C = ca + 0x78ull * vi;
        std::array<uint8_t, 0x78> cb{};
        if (!ca || !go.read(C, cb.data(), cb.size())) throw Missing{"a view cache [[m+0x38]] + 0x78 view (tag 14)"};
        pr::ShapeViewCache& R = L->caches[vi];
        std::memcpy(&R.key, &cb[0x68], 8), std::memcpy(&R.word, &cb[0x70], 4), R.flags = cb[0x74];
        R.records = L->rec_store.emplace_back(cap).data();
        uint64_t rbase;
        std::memcpy(&rbase, &cb[0], 8);
        if (rbase) g_cache_records[rbase] = {R.records, cap};
        for (int q = 0; q < pr::ShapeQueue::kCount; q++) {
            uint64_t qa;
            uint16_t qn;
            std::memcpy(&qa, &cb[0x08 + 0x10 * q], 8), std::memcpy(&qn, &cb[0x10 + 0x10 * q], 2);
            std::vector<pr::ShapeListRecord*>& qs = L->queue_store.emplace_back(cap + qn);
            R.queues[q].records = qs.data(), R.queues[q].count = qn;
            // (a kept queue: its records as at the call; their items by address)
            std::vector<pr::ShapeListRecord>& kept = L->rec_store.emplace_back(qn);
            for (uint32_t j = 0; j < qn; j++) {
                const uint64_t RA = need<uint64_t>(go, qa + 8ull * j, "a view cache queue's records [C+8+0x10k] (8 x count)");
                std::array<uint8_t, 0x18> rb{};
                if (!go.read(RA, rb.data(), rb.size())) throw Missing{"a view cache queue's record (0x18 bytes at each pointer)"};
                pr::ShapeListRecord& x = kept[j];
                uint64_t ia;
                std::memcpy(&x.sort_key, &rb[0], 8), std::memcpy(&x.mask, &rb[8], 4), std::memcpy(&x.sub_index, &rb[0xc], 2);
                std::memcpy(&x.state, &rb[0xe], 2), std::memcpy(&ia, &rb[0x10], 8);
                const auto f = L->item_at.find(ia);
                if (f == L->item_at.end()) throw Missing{"a kept record's shape item not among the model's"};
                x.item = f->second;
                qs[j] = &x;
                g_kept_records[RA] = &x;
            }
        }
    }
    D.view_caches = L->caches.data();
    // (the views: camera records, the view bits b[V+3]; lists hr's own)
    std::map<const pc::CullView*, pr::ShapeListView*> view_of;
    for (const pc::ViewCullRecord& r : v.recs) {
        if (!r.view) break;
        if (view_of.count(r.view)) continue;
        pr::ShapeListView& V = L->views.emplace_back();
        V.view_index = r.view->view_index, V.view_bits = r.view->unk_03;
        const pc::ViewCamera* C = r.view->cameras[D.camera];
        if (!C) throw Missing{"the view's camera record [V+0x18+8k] (tag 16)"};
        pr::ShapeListCamera& c = L->cams.emplace_back();
        std::memcpy(c.side_planes, C->record.side_planes, sizeof c.side_planes);
        std::memcpy(c.view_rows, C->record.view_rows, sizeof c.view_rows);
        c.near_distance = C->record.near_distance, c.lod_scale = C->fade_scale;
        V.cameras[D.camera] = &c;
        if (!L->runs_of.empty()) {   // (the run lists: the camera's cull volume +0x290 and the view's occluder [V+0x818])
            const size_t vi = (size_t)(r.view - v.views.data());
            const uint64_t VA = views + 0x830ull * vi;
            const uint64_t CA = need<uint64_t>(go, VA + 0x18 + 8ull * D.camera, "a view (tag 15)");
            std::array<uint8_t, 0xe8> cb{};
            if (!CA || !go.read(CA + 0x290, cb.data(), cb.size())) throw Missing{"the camera's cull volume [V+0x18+8c]+0x290 (tag 16)"};
            pc::CullVolume& cv = L->volumes.emplace_back();
            std::memcpy(cv.min, &cb[0], 16), std::memcpy(cv.max, &cb[0x10], 16);
            for (int p = 0; p < 6; p++) std::memcpy(cv.planes[p].normal, &cb[0x20 + 0x20 * p], 16), std::memcpy(&cv.planes[p].d, &cb[0x30 + 0x20 * p], 4);
            std::memcpy(&cv.plane_count, &cb[0xe0], 4), std::memcpy(&cv.test_box, &cb[0xe4], 4);
            V.cull_volumes[D.camera] = &cv;
            const uint64_t O = need<uint64_t>(go, VA + 0x818, "a view (tag 15)");
            if (O) {
                if (V.view_index != 0 || !scene.engine_occluder()) throw Missing{"the view's occluder [V+0x818] (SceneInputs::engine_occluder, view 0's)"};
                if (!L->occluder.o.levels && !L->occluder.read(*scene.engine_occluder())) throw Missing{"the view's occluder [V+0x818] (a whole block)"};
                V.occluder = &L->occluder.o;
            }
        }
        for (int q = 0; q < pr::ShapeQueue::kCount; q++) V.lists[q].entries = L->list_store.emplace_back(4 * cap + 64).data();
        view_of[r.view] = &V;
    }
    for (const pc::ViewCullRecord& r : v.recs) {
        if (!r.view) break;
        pr::ShapeViewRecord& x = L->vrs.emplace_back();
        x.view = view_of[r.view], x.camera_mask = r.mask, x.record_mask = r.unk_14;
        x.bytes = (uint32_t)r.unk_18 | (uint32_t)r.biased_lod << 8 | (uint32_t)r.lod << 16 | (uint32_t)r.flags << 24;
        x.lod_distance = r.fade;
    }
    L->vrs.emplace_back();   // (the terminator: a null view)
    // (the push object [m+0x50] (h+0x12), or the instances' +0x90 with InstanceFlag::kEntryFrom90)
    if (const uint64_t PO = u64(0x50)) M.push_object = reinterpret_cast<const void*>(PO), M.push_count = need<uint16_t>(go, PO + 0x12, "the push object [m+0x50] +0x12 (tag 8)");
    if (o.model.instance_set) {
        for (const pc::Instance* I : v.iptrs) {
            pr::ShapeListInstance& x = L->insts.emplace_back();
            x.flags = I->flags, x.push_object = reinterpret_cast<const void*>(I->unk_90);
            if ((x.flags & pr::ShapeListInstance::kPush) && I->unk_90) x.push_count = need<uint16_t>(go, I->unk_90 + 0x12, "an instance's push object [I+0x90] +0x12");
            L->inst_ptrs.push_back(&x);
        }
        L->iset.instances = L->inst_ptrs.data(), L->iset.count = (uint16_t)L->inst_ptrs.size();
        M.instance_set = &L->iset;
    }
    L->push_entries.resize(4096);
    L->push.capacity = 4096, L->push.entries = L->push_entries.data();   // (hr's own push list: the region's output)
    L->ctx.push_list = &L->push;
    // (the cascade tests: the sun shadow record as the renderer reads it, the inline sphere test only)
    if (const SceneInputs::SunShadowRecord* sr = scene.sun_shadow_record()) {
        L->cplanes.resize(sr->records.size());
        for (size_t c = 0; c < sr->records.size(); c++) {
            L->cplanes[c].plane_count = sr->records[c].plane_count;
            std::memcpy(L->cplanes[c].planes, sr->records[c].planes, sizeof L->cplanes[c].planes);
        }
        for (int c = 0; c < 16; c++) L->ctx.shadows.cascade_skip_limit[c] = sr->skip_limit[c];
        pc::SunShadow& F = L->F;
        F.box_test_fn = sr->box_fn, F.box_test_adj = sr->box_adj, F.box_test_vfn = sr->box_resolved;
        F.sphere_test_fn = sr->sphere_fn, F.sphere_test_adj = sr->sphere_adj, F.sphere_test_vfn = sr->sphere_resolved;
        F.cascade_count = sr->cascade_count, F.unk_2b0 = sr->unk_2b0;
        F.planes_count = (uint32_t)std::min<size_t>(sr->planes_count, L->cplanes.size());
        F.cascade_planes = L->cplanes.data();
        L->ctx.shadows.shadow_count = 1, L->ctx.shadows.shadows = &F;
        for (const pc::ViewCullRecord& r : v.recs)
            if (r.view && r.view->view_index != 0 && sr->shadow_count > 1) throw Missing{"the sun shadow of a view other than 0"};
    } else {
        for (const pc::ViewCullRecord& r : v.recs)
            if (r.view && (r.flags & 0x10)) throw Missing{"the sun shadow record (SceneInputs::sun_shadow_record)"};
    }
    if (no_class) throw Missing{"a shape item's class slots (record tag 53: [SI] as in memory, then [[SI]+0x30 / +0x38 / +0x40 / +0x50 / +0x60] as guest addresses)"};
    if (!g.default_shape_at) throw Missing{"the shape lists' defaults (record tag 54: [g_84ca3100], [g_84cb5d60], [g_84cb5d80], [g_84cb5d88], [g_84cb5d90], [g_84cb5928] as guest addresses)"};
    pr::cull_cpu_shapes_shape_lists(M, L->vrs.data(), L->ctx, g, 0);   // (a5: read by non-default cascade functions only)
    // (the result: every list entry by view, queue and shape item index)
    std::vector<PortShapeRecord>& out = g_port_lists[inst];
    out.clear();
    std::map<const pr::ShapeListItem*, uint64_t> si_of;
    for (const auto& [SI, it] : L->item_at) si_of[it] = SI;
    for (const pr::ShapeListView& V : L->views)
        for (int q = 0; q < pr::ShapeQueue::kCount; q++)
            for (int32_t j = 0; j < V.lists[q].count; j++) {
                const pr::ShapeListRecord& x = *V.lists[q].entries[j];
                const auto sx = si_of.find(x.item);
                out.push_back({V.view_index, (uint8_t)q, x.item ? x.item->entry_index : (uint16_t)0xffff, x.mask, x.state, x.sort_key,
                               sx != si_of.end() ? sx->second : 0});
                t.records++;
            }
    std::map<uint16_t, PortRuns>& ro = g_port_runs[inst];
    ro.clear();
    for (const auto& [e, per_view] : L->runs_of) {
        if (per_view.empty() || !per_view[0]) continue;
        const pr::ItemSubmeshRuns& lr = *per_view[0];
        PortRuns& x = ro[e];
        x.lod = lr.lod;
        for (const pr::SubmeshRange* s = lr.runs; s && s->count != 0; s++) x.runs.push_back({s->first, s->count, s->lod});   // (draw_view_list: until a run of count 0)
    }
    t.run++;
    if (u64(0x48)) set_draws_run(go, scene, m, mb, *L, v, inst);   // (an instance set's model: its records' instanced draws)
    for (const auto& [SI, it] : L->item_at) g_item_refs[it] = {SI, m, inst, nvi, L.get()};
    g_list_objects.push_back(std::move(L));
}

// ---- the instanced drawer (draw_occlusion_gated_b) per render job -------------------------------------------------

std::map<uint32_t, std::vector<PortSetDraw>> g_set_draws;
std::vector<pr::DrawerEntry> g_drawer_table;   // (record tag 61; empty: not handed over)
struct DrawerTally {
    size_t models = 0, calls = 0, drawn = 0, records = 0, other_pass = 0;
    std::map<std::string, int> left;
} g_drawer_tally;

/// The drawer table (record tag 61): 512 entries, the functions as guest code addresses
void drawer_table_read(const GuestObjects& go) {
    g_drawer_table.clear();
    for (const GuestObjects::Range* r : go.records(GuestTag::kDrawerTable)) {
        if (r->bytes.size() < 16ull * pr::kDrawerTableEntries) continue;
        g_drawer_table.resize(pr::kDrawerTableEntries);
        std::memcpy(g_drawer_table.data(), r->bytes.data(), 16ull * pr::kDrawerTableEntries);
        break;
    }
}

/// One render job's context as job_context_setup leaves it (render/job_context.h) from the job's handed-over inputs,
/// and the drawer's view of it
struct JobObjects {
    pr::JobKey K{};
    pr::JobPass P{};
    std::vector<pr::JobPassView> views;
    std::vector<pr::JobPassTableEntry> table;
    std::vector<uint64_t> table_items;
    std::array<pc::ArenaSlot, 3> slots{};
    pr::JobContext jc{};
    pr::RenderPass rp;
    pr::JobHolder holder;
    pr::InstanceDrawContext ctx;
    uint32_t vi = 0, draw_flags = 0;
    const uint8_t* view_bytes = nullptr;
};

bool job_objects(const PassCull& pcl, JobObjects& j) {
    if (pcl.job_inputs.size() != PassCull::kJobInputsSize) return false;
    const uint8_t* b = pcl.job_inputs.data();
    static_assert(sizeof(pr::JobKey) == 0xb0 && sizeof(pr::JobPass) == 0x5d0 && sizeof(pr::JobPassView) == 0x480);
    std::memcpy(&j.K, b, 0xb0), std::memcpy(&j.P, b + 0xb0, 0x5d0);
    const uint8_t* vb = b + 0x680;
    const uint8_t* eb = b + 0xb00;
    std::memcpy(&j.vi, b + 0xb20, 4), std::memcpy(&j.draw_flags, b + 0xb24, 4);
    j.view_bytes = vb;
    // (the pass's views: the job's view i at its index, as the setup reads it; the others are not read)
    j.views.assign(std::max<uint32_t>(j.P.view_count, j.vi + 1u), pr::JobPassView{});
    std::memcpy(&j.views[j.vi], vb, 0x480);
    j.P.views = j.views.data();
    // (P+0x450's entry and its item, when the key names one)
    j.P.table = nullptr;
    if (j.K.table_index != -1) {
        const uint32_t ti = (uint32_t)j.K.table_index < j.P.table_count ? (uint32_t)j.K.table_index : 0u;
        j.table.assign(std::max<uint32_t>(j.P.table_count, ti + 1u), pr::JobPassTableEntry{});
        pr::JobPassTableEntry& e = j.table[ti];
        std::memcpy(&e, eb, 0x18);
        const uint32_t ii = e.count > e.index ? e.index : 0u;
        j.table_items.assign(std::max<uint32_t>(e.count, ii + 1u), 0);
        std::memcpy(&j.table_items[ii], eb + 0x18, 8);
        e.items = j.table_items.data();
        j.P.table = j.table.data();
    }
    pr::JobContextInputs in;
    in.job = reinterpret_cast<uint64_t>(&j.holder), in.slots = j.slots.data(), in.core_tls_slot = 0;
    pr::job_context_setup(j.jc, j.P, j.K, in);
    // (the drawer's context: the same object, ctx = sp+0x108)
    pr::draw_context_values(j.ctx, j.jc);
    j.rp.view_slot = j.P.view_slot, j.rp.unk_09 = j.P.mode_select, j.rp.queue_flags = j.P.queue_flags, j.rp.main_view_index = (int8_t)j.P.unk_0b;
    j.rp.flags = j.P.flags, j.rp.view_count = j.P.view_count;
    j.ctx.pass = &j.rp, j.ctx.job = &j.holder;
    j.ctx.instance_mask = j.jc.unk_0c, j.ctx.unk_4c = j.jc.rect_area;
    j.ctx.conditional_block = nullptr, j.ctx.conditional_index = j.jc.unk_c8;   // (+0xc0 0, +0xc8 -1)
    return true;
}

/// An instance set model's drawer objects, kept for the present: the set as the instance cull left it (its views kept
/// alive), the recorder's maps, the shape items as the drawer reads them. Used by set_draws_run per hr layer and by the
/// probe set's render jobs (cull_port_set_draw)
struct SetDrawer {
    const GuestObjects* go = nullptr;
    const ListObjects* L = nullptr;
    std::shared_ptr<ViewsObjects> views;
    pr::InstanceSetParams params;
    pr::InstanceDrawSet S;
    DrawerRecorder d;
    // (the records' shape items: their resource [SI+0x68] (LOD lists, LOD count, mesh kind), path flags, query)
    struct ItemHost {
        pr::ShapeItem si;
        pr::InstancedShapeResource res;
        pr::ShapeFshp fshp;
        std::vector<pr::ShapeLodMesh> meshes;
        std::vector<pr::LodDrawList> lists;
    };
    std::map<uint64_t, ItemHost> items;
    pr::DrawModel dm;
    ItemHost& item_of(uint64_t SI) {
        if (const auto it = items.find(SI); it != items.end()) return it->second;
        ItemHost& h = items[SI];
        std::array<uint8_t, 0x90> b{};
        if (!go->read(SI, b.data(), b.size())) throw Missing{"a shape item (tag 12)"};
        uint64_t SL, OQ;
        std::memcpy(&SL, &b[0x68], 8), std::memcpy(&OQ, &b[0x80], 8);
        std::array<uint8_t, 0x6a8> sb{};
        if (!SL || !go->read(SL, sb.data(), sb.size())) throw Missing{"a shape item's resource [SI+0x68] 0x6a8 (tag 21)"};
        pr::InstancedShapeResource& r = h.res;
        r.lod_count = sb[0x69c], r.geometry_mode = sb[0x69e], r.mesh_kind = (pr::MeshKind)sb[0x69f];
        std::memcpy(&r.mesh_task_count, &sb[0x6a4], 4);
        uint64_t LL;
        std::memcpy(&LL, &sb[0x638], 8);
        h.lists.assign(std::max<uint32_t>(r.lod_count, 1u), pr::LodDrawList{});
        if (LL) h.lists[0].flags = need<uint8_t>(*go, LL + 0x58, "a shape's LOD 0 list [[SI+0x68]+0x638] +0x58 (tag 21's list)");
        r.lod_draw_lists = h.lists.data();
        // (its FSHP's LOD meshes as region E2 read them, their index buffers the recorder's LOD stand-ins)
        const auto li = L->item_at.find(SI);
        const pr::ShapeFshp* f = li != L->item_at.end() && li->second->slots ? li->second->slots->fshp : nullptr;
        if (f) {
            if (f->lod_count > sizeof kLodTag) throw Unreached{"an fshp with more than 16 LODs"};
            h.meshes.assign(f->lod_meshes, f->lod_meshes + f->lod_count);
            for (uint32_t l = 0; l < f->lod_count; l++) h.meshes[l].index_buffer = &kLodTag[l];
            h.fshp.lod_meshes = h.meshes.data(), h.fshp.lod_count = f->lod_count;
            r.fshp = &h.fshp;
        }
        pr::ShapeItem& si = h.si;
        si.model = &dm, si.shape = &r;
        std::memcpy(&si.shape_index, &b[0x18], 2), std::memcpy(&si.lod_limit_bits, &b[0x1e], 2);
        std::memcpy(&si.path_flags, &b[0x54], 4), std::memcpy(&si.instance_count, &b[0x5c], 2);
        si.entry_stride = b[0x5f];
        si.occlusion_query = reinterpret_cast<const void*>(OQ);   // (passed to the hooks only)
        return h;
    }
};
std::map<uint64_t, std::unique_ptr<SetDrawer>> g_set_drawers;   // (by guest model)
std::shared_ptr<ViewsObjects> g_views_current;

/// (b4) The instanced drawer for the instance set model m (its E2 records g_port_lists[inst], its instance set after the
/// instance cull v.iset) in every hr layer's render job: per record the job's record loop would draw (its mask & the
/// job's item mask), draw_occlusion_gated_b on the port with the record's LOD and the job's draw flags; the drawn
/// instances recorded by the hooks above
void set_draws_run(const GuestObjects& go, const SceneInputs& scene, uint64_t m, const std::array<uint8_t, 0x300>& mb, ListObjects& L,
                   ViewsObjects& v, uint32_t inst) {
    DrawerTally& t = g_drawer_tally;
    std::vector<PortSetDraw>& out = g_set_draws[inst];
    out.clear();
    try {
        if (g_drawer_table.empty()) throw Missing{"the drawer table (record tag 61)"};
        auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
        const uint64_t X = u64(0x48);
        // (the set as the loops read it: the instance cull's set, its parameters' flags h[[X+8]+0x10], the walk's count
        // h[X+0x22])
        std::array<uint8_t, 0x28> xb{};
        if (!go.read(X, xb.data(), xb.size())) throw Missing{"the instance set [m+0x48] (tag 5)"};
        uint64_t xp;
        std::memcpy(&xp, &xb[8], 8);
        auto sdp = std::make_unique<SetDrawer>();
        SetDrawer& sd = *sdp;
        sd.go = &go, sd.L = &L, sd.views = g_views_current;
        pr::InstanceSetParams& params = sd.params;
        if (xp) params.flags = need<uint16_t>(go, xp + 0x10, "the instance set's parameters [X+8] +0x10 (tag 5)");
        pr::InstanceDrawSet& S = sd.S;
        static_cast<pc::InstanceSet&>(S) = v.iset;
        S.params = xp ? &params : nullptr;
        std::memcpy(&S.draw_count, &xb[0x22], 2);
        if (S.draw_count > S.instance_count) throw Unreached{"an instance set walking past the instances the cull built (h[X+0x22] > h[X+0x24])"};
        DrawerRecorder& d = sd.d;
        d.set = &S, d.set_handle = X;
        for (uint32_t i = 0; i < pr::kDrawerTableEntries; i++)
            if (!(g_drawer_table[i].adjust & pr::DrawerEntry::kVirtual)) d.index_of_function.emplace(g_drawer_table[i].function, i);
        // (the binds are hr's to make; here they name the instance drawn next. The program's locations: the vertex slot
        // 0 for both binds (mode kGraphics). The instances' uniform objects [I+0x10] (shared by a set's instances, the
        // member the instance's slot ((h[I+0x88] >> 2) & 3) · h[I+0x84] + (h[I+0x88] & 3), VisibleEntry::slot): host
        // stand-ins whose member address is the member index · 0x100 (UBO alignment, size 1, copy 0, base 0))
        d.locations.instance_location = d.locations.second_location = 0xffffff00u;
        d.program.locations = &d.locations;
        static const pr::UniformObjectVtable kRecordVt{pr::kUboAlignmentGet, pr::kUniformBlockBind};
        for (const InstanceHost& h : v.ihosts) {
            if (!h.inst.unk_10) continue;
            const uint32_t element = ((uint32_t)(h.inst.unk_88 >> 2) & 3) * h.inst.unk_84 + (h.inst.unk_88 & 3);
            if (!d.instance_of.emplace(std::make_pair(h.inst.unk_10, element), h.guest).second)
                throw Unreached{"two instances of one uniform object member [I+0x10]"};
            pr::UniformObject& u = d.objects[h.inst.unk_10];
            u.vtable = &kRecordVt, u.size = 1, u.element_count = 0xffff, u.copies = 0, u.base_address = 0;
        }
        for (InstanceHost& h : v.ihosts)   // (the instances' depth bits objects [I+0x90]: their view bits +0x12)
            if (h.inst.unk_90 && h.has_near) {
                pr::InstanceConditionalBlock& c = d.conditional[h.inst.unk_90];
                c.near_views = h.near.near_views, c.slot_flags = d.block_flags.data();
            }
        sd.dm.unk_48 = X;
        std::memcpy(&sd.dm.blocks_per_view, &mb[0xf4], 2);
        auto item_of = [&](uint64_t SI) -> SetDrawer::ItemHost& { return sd.item_of(SI); };
        static const int kLayers[] = {SceneInputs::kPassCullDepth, SceneInputs::kPassCullColour, 0, 1, 2};
        const auto lists = g_port_lists.find(inst);
        for (const int layer : kLayers) {
            const PassCull* pcl = scene.pass_cull(layer);
            auto j = std::make_unique<JobObjects>();
            if (!pcl || !job_objects(*pcl, *j)) {
                t.left["not handed over: a layer's job context setup inputs (layer " + std::to_string(layer) + ")"]++;
                continue;
            }
            d.camera_view = j->ctx.view_index;
            // (the pass view's camera: [view i]+0x60, the job's view)
            const uint8_t* cb = j->view_bytes + 0x60;
            std::memcpy(d.camera.side_planes, cb + 0x08, 0x40), std::memcpy(d.camera.view_columns, cb + 0x108, 0x40);
            std::memcpy(&d.camera.near_distance, cb + 0x1c8, 4), std::memcpy(&d.camera.far_distance, cb + 0x1cc, 4);
            if (d.camera_view != j->vi) d.camera_view = 0xffffffffu;   // (a view other than the one handed over: pass_view_camera throws)
            if (lists == g_port_lists.end()) continue;
            for (const PortShapeRecord& r : lists->second) {
                t.records++;
                if (!(r.mask & j->K.item_mask) || !r.item) {   // (the record loop's test)
                    t.other_pass++;
                    continue;
                }
                SetDrawer::ItemHost& ih = item_of(r.item);
                PortSetDraw& pd = out.emplace_back();
                pd.layer = layer, pd.view = r.view, pd.queue = r.queue, pd.shape = r.shape;
                d.out = &pd.drawn, d.have_current = false;
                d.lists = ih.lists.data(), d.list_count = (uint32_t)ih.lists.size();
                const uint32_t lod = r.state >> pr::RecordState::kLodShift & pr::RecordState::kLodMask;
                g_drawer = &d;
                try {
                    pr::draw_occlusion_gated_b(ih.si, j->ctx, lod, j->draw_flags, g_drawer_table.data());
                } catch (...) {
                    g_drawer = nullptr;
                    throw;
                }
                g_drawer = nullptr;
                t.calls++, t.drawn += pd.drawn.size();
            }
        }
        t.models++;
        g_set_drawers[m] = std::move(sdp);
    } catch (const Missing& e) {
        g_drawer = nullptr;
        out.clear();
        t.left["not handed over: " + e.what]++;
    } catch (const Unreached& e) {
        g_drawer = nullptr;
        out.clear();
        t.left[std::string("not adapted: ") + e.hook]++;
    }
}

/// (G) cull_cpu_shapes region G's per-present inputs: the defaults (record tag 58) and the member table (tag 58's
/// object [[[g_84cb5a08]]+0xa0], 16 entries of 0xc: the offset at +4)
std::map<uint32_t, PortUnitBlocks> g_port_units;
bool g_blocks_globals(const GuestObjects& go, uint32_t frame, pr::BlocksGlobals& g) {
    g = {};
    bool rec = false;
    for (const GuestObjects::Range* r : go.records(GuestTag::kBlocksDefaults)) {
        if (r->bytes.size() < 32) continue;
        uint64_t w[4];
        std::memcpy(w, r->bytes.data(), 32);
        g.default_blocks_update = w[0], g.default_unit_update = w[1], g.default_shape_count = w[2], g.default_material_count = w[3];
        rec = true;
        break;
    }
    const uint64_t l = image_address(go, 0x84cb5a08);
    uint64_t l1 = 0, l2 = 0, T = 0;
    if (!rec || !l || !go.read(l, &l1, 8) || !go.read(l1, &l2, 8) || !go.read(l2 + 0xa0, &T, 8)) return false;
    for (int i = 0; i < 16; i++)
        if (!go.read(T + 0xcull * i + 4, &g.members.offset[i], 4)) return false;
    g.frame_half = frame;   // (w[[[g_84ca6db8]]+0xc], 0x800a1ce4..0x800a1cf4: the view loop's frame word)
    return true;
}

/// (G) Region G's host objects for one model
struct BlocksObjects {
    pr::BlocksVtable vt;
    pr::BlocksModel M;
    std::vector<uint8_t> lod_blocks;
    std::deque<pb::ShapeRes> res;
    std::vector<pb::ShapeItem> items;
    std::deque<std::vector<uint8_t>> slot_recs;   // (0x48 each: +8 the block's host address, +0x10 the map counter)
    std::deque<std::array<uint8_t, 0x100>> blocks;
    std::deque<std::vector<uint8_t>> stagings;
    std::vector<pr::BlocksShapeRecord> records;
    std::vector<void*> shapes, materials;
    pb::ShapeModel sm;
    pb::Skeleton skel;
    std::vector<pb::Mat44> world;
    std::vector<pb::Bone> bones;
    std::vector<pb::BoneRecord> brecs;
    nn::g3d::ResSkeleton rs{};
    std::vector<int16_t> to_bone;
    std::vector<nn::util::MatrixRowMajor4x3f> inv;
    std::vector<nn::util::MatrixColumnMajor4x3f> world_col;
    nn::g3d::SkeletonObj pal{};
    std::deque<std::vector<float>> pblocks;
    BlocksHost host;
    /// (a material's host objects for ubo_material_copy_write)
    struct Mat {
        pb::Material mat;
        pb::MaterialShading sh;
        pb::ParamTable tab;
        const pb::ParamTable* tp = nullptr;
        std::vector<pb::ParamRecord> recs;
        std::vector<int32_t> offs;
        std::vector<uint32_t> shared_mask, dshared, dcopies;
        std::vector<pb::GfxBuffer> bufs;
        std::deque<std::vector<uint8_t>> blocks;
        std::vector<uint8_t> values;
    };
    std::deque<Mat> mats;
    std::vector<int> mat_index;   // (per material k: its entry in mats, -1: not handed over)
};

/// (G) A material's ubo_material_copy_write inputs from tags 78 / 79 into x; false: why set
bool g_material(const GuestObjects& go, uint64_t M, BlocksObjects::Mat& x, std::string& why) {
    const GuestTag T = GuestTag::kMaterialCopy;
    std::array<uint8_t, 0x80> mb{};
    if (!go.read(M, mb.data(), mb.size(), T)) return why = "the material M 0x80", false;
    auto q = [&](const uint8_t* p, size_t o) { uint64_t v; std::memcpy(&v, p + o, 8); return v; };
    const uint64_t sh = q(mb.data(), 0);
    std::array<uint8_t, 0xa8> sb{};
    uint64_t X = 0;
    std::array<uint8_t, 0x50> xb{};
    if (!sh || !go.read(sh, sb.data(), sb.size(), T)) return why = "the shading [M] 0xa8", false;
    if (!go.read(q(sb.data(), 0x10), &X, 8, T) || !X || !go.read(X, xb.data(), xb.size(), T)) return why = "the parameter table [[sh+0x10]]", false;
    uint16_t np = 0;
    std::memcpy(&np, &xb[0x4a], 2);
    const uint64_t recs = q(xb.data(), 0x20);
    x.recs.assign(np ? np : 1, {});
    uint32_t vmax = 0;
    if (np) {
        bool found = false;
        for (const GuestObjects::Range* r : go.records(GuestTag::kMaterialRecords)) {
            if (r->bytes.size() < 16 + 0x18ull * np || q(r->bytes.data(), 0) != recs || q(r->bytes.data(), 8) != np) continue;
            for (uint32_t i = 0; i < np; i++) {
                const uint8_t* p = r->bytes.data() + 16 + 0x18ull * i;
                x.recs[i].converter = q(p, 0);
                std::memcpy(&x.recs[i].value_offset, p + 0x10, 2), x.recs[i].type = p[0x12];
                vmax = std::max<uint32_t>(vmax, x.recs[i].value_offset);
            }
            found = true;
            break;
        }
        if (!found) return why = "the parameter records (record tag 79)", false;
    }
    x.tab.records = x.recs.data(), x.tab.count = np, x.tp = &x.tab;
    const uint32_t words = (np + 31u) / 32u;
    x.offs.assign(np ? np : 1, -1), x.shared_mask.assign(words ? words : 1, 0);
    if (np && !go.read(q(sb.data(), 0x60), x.offs.data(), 4ull * np, T)) return why = "the block offsets [sh+0x60]", false;
    if (np && !go.read(q(sb.data(), 0x80), x.shared_mask.data(), 4ull * words, T)) return why = "the shading's mask [sh+0x80]", false;
    x.sh.table = &x.tp, x.sh.block_offsets = x.offs.data(), x.sh.shared_mask = x.shared_mask.data();
    std::memcpy(&x.sh.always_write, &sb[0xa4], 2);
    pb::MaterialDirty& d = x.mat.dirty;
    std::memcpy(&d.copy_count, &mb[0x20], 4), std::memcpy(&d.words, &mb[0x24], 4), std::memcpy(&d.unk_18, &mb[0x28], 4);
    d.flags = mb[0x2c], d.copy_dirty = mb[0x2d];
    if (d.copy_count < 1 || d.copy_count > 8 || d.words < 1 || d.words >= 64) return why = "the dirty state's counts", false;
    x.dshared.assign((size_t)d.words, 0), x.dcopies.assign((size_t)d.words * d.copy_count, 0);
    if (!go.read(q(mb.data(), 0x10), x.dshared.data(), 4ull * d.words, T) || !go.read(q(mb.data(), 0x18), x.dcopies.data(), 4ull * x.dcopies.size(), T))
        return why = "the dirty masks [M+0x10] / [M+0x18]", false;
    d.shared = x.dshared.data(), d.copies = x.dcopies.data();
    x.mat.block_size = q(mb.data(), 0x60), x.mat.unk_68 = q(mb.data(), 0x68);
    if (!x.mat.block_size || x.mat.block_size > 0x1000) return why = "a material block over 0x1000 bytes or none", false;
    // (the per-copy buffers: each copy's block at its pool's CPU mapping, in host memory with room for the writer's 0x30)
    const uint64_t bufs = q(mb.data(), 0x40);
    x.bufs.assign((size_t)d.copy_count, {});
    for (int32_t c = 0; c < d.copy_count; c++) {
        uint64_t NB = 0, pool = 0, off = 0, cpu = 0, mem = 0;
        if (!go.read(bufs + 0x48ull * c + 1, &x.bufs[c].flags, 1, T) || !go.read(bufs + 0x48ull * c + 8, &NB, 8, T) || !NB ||
            !go.read(NB + 8, &pool, 8, T) || !go.read(NB + 0x10, &off, 8, T) || !pool || !go.read(pool + 0x20, &cpu, 8, T) || !go.read(pool + 8, &mem, 8, T))
            return why = "a copy's buffer record, NVNbuffer or pool [M+0x40]", false;
        std::vector<uint8_t>& blk = x.blocks.emplace_back(x.mat.block_size + 0x40, 0);
        if (!go.read((cpu ? cpu : mem) + off, blk.data(), x.mat.block_size, T)) return why = "a copy's block at its pool's CPU mapping (dev 3)", false;
        x.bufs[c].nvn_buffer = (uint64_t)(uintptr_t)blk.data();
    }
    x.mat.buffers = x.bufs.data();
    x.values.assign(vmax + 0x40, 0);
    if (np && !go.read(q(mb.data(), 0x48), x.values.data(), x.values.size(), T)) return why = "the value store [M+0x48]", false;
    x.mat.values = x.values.data();
    x.mat.shading = &x.sh;
    return true;
}

/// (G) cull_cpu_shapes region G on the port for the model m, after region E2 (the view loop's result bit 0)
void g_run(const GuestObjects& go, uint64_t m, const pr::BlocksGlobals& g, ViewsObjects& v, int32_t count, uint32_t inst) {
    auto B = std::make_unique<BlocksObjects>();
    std::array<uint8_t, 0x300> mb{};
    if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
    auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
    pr::BlocksModel& M = B->M;
    bool cls = false;
    for (const GuestObjects::Range* r : go.records(GuestTag::kBlocksClass)) {
        if (r->bytes.size() < 48) continue;
        uint64_t w[6];
        std::memcpy(w, r->bytes.data(), 48);
        if (w[0] != m) continue;
        B->vt.material_count = w[1], B->vt.shape_count = w[2], B->vt.blocks_update = w[3], B->vt.pre_update = w[4], B->vt.unit_update = w[5];
        cls = true;
        break;
    }
    if (!cls) throw Missing{"the model's region G vtable slots (record tag 57)"};
    M.vtable = &B->vt;
    std::memcpy(&M.view_result, &mb[0x0c], 4), std::memcpy(&M.state, &mb[0x12], 2), std::memcpy(&M.ring, &mb[0x14], 2);
    M.camera_index = need<uint8_t>(go, u64(0x38) + 0x22, "the pass bits [m+0x38] (tag 3)");
    uint32_t nvi = 0;
    for (int32_t i = 0; i < count; i++) nvi = std::max<uint32_t>(nvi, v.views[i].view_index + 1u);
    B->lod_blocks.resize(0x100ull * nvi);
    if (nvi && !go.read(u64(0x40), B->lod_blocks.data(), B->lod_blocks.size())) throw Missing{"the LOD blocks [m+0x40] 0x100 per view index"};
    M.lod_blocks = B->lod_blocks.data();
    M.instance_set = reinterpret_cast<const void*>(u64(0x48));
    M.billboard = mb[0xf1];
    std::memcpy(&M.shape_count, &mb[0xf4], 2), std::memcpy(&M.material_count, &mb[0xf6], 2);
    std::memcpy(M.offset, &mb[0x2d0], 12), std::memcpy(M.translation, &mb[0x2ec], 12);
    std::memcpy(&M.lod_mask, &mb[0x2f8], 4), std::memcpy(&M.placement_flags, &mb[0x2fc], 2);
    const uint32_t ns = M.shape_count;
    const uint32_t cur = M.ring & pb::RingState::kCopyMask;
    const uint32_t ncopy = (M.ring >> 2 & 3) ? (M.ring >> 2 & 3) : 1;
    // (the shape entries [m+0x100] 0x70 each: fshp +0, the slot fields +0x8..+0xf, slots +0x20, staging +0x50 / +0x58)
    const uint64_t EN = u64(0x100);
    B->items.resize(ns);
    for (uint32_t s = 0; s < ns; s++) {
        std::array<uint8_t, 0x70> eb{};
        if (!go.read(EN + 0x70ull * s, eb.data(), eb.size())) throw Missing{"a shape entry [m+0x100] (tag 13)"};
        auto e64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &eb[off], 8); return x; };
        pb::ShapeItem& it = B->items[s];
        pb::ShapeRes& r = B->res.emplace_back();
        r.bone = need<uint16_t>(go, e64(0) + 0x54, "a shape entry's fshp [E+0] (tag 56)");
        r.block_word_30 = need<uint8_t>(go, e64(0) + 0x5a, "a shape entry's fshp [E+0] (tag 56)");
        it.res = &r;
        std::memcpy(&it.flags, &eb[8], 4);
        it.copy_count = eb[0xc], it.per_view = eb[0xd], it.enabled = eb[0xe], it.view_stride = eb[0xf];
        if (const uint64_t SL = e64(0x20)) {
            const uint32_t n = it.per_view ? (uint32_t)(it.copy_count ? it.copy_count : 1) * (it.view_stride ? it.view_stride : 1) : ncopy;
            std::vector<uint8_t>& sr = B->slot_recs.emplace_back(0x48ull * n);
            for (uint32_t k = 0; k < n; k++) {
                const uint64_t NB = need<uint64_t>(go, SL + 0x48ull * k + 8, "a shape entry's slot records [E+0x20] (tag 59)");
                const uint64_t pool = need<uint64_t>(go, NB + 8, "a slot's NVNbuffer (tag 59)");
                const uint64_t off = need<uint64_t>(go, NB + 0x10, "a slot's NVNbuffer (tag 59)");
                const uint64_t cpu = need<uint64_t>(go, pool + 0x20, "a slot buffer's pool (tag 59)"), mem = need<uint64_t>(go, pool + 8, "a slot buffer's pool (tag 59)");
                std::array<uint8_t, 0x100>& blk = B->blocks.emplace_back();
                if (!go.read((cpu ? cpu : mem) + off, blk.data(), blk.size())) throw Missing{"a slot's block at its pool's CPU mapping (tag 59, dev 3)"};
                uint8_t* const hp = blk.data();
                std::memcpy(&sr[0x48ull * k + 8], &hp, 8);
                B->host.counters.push_back(reinterpret_cast<uint32_t*>(&sr[0x48ull * k + 0x10]));
            }
            it.slots = reinterpret_cast<pb::ShapeSlot*>(sr.data());
        }
        it.staging_size = e64(0x58);
        const int64_t sz = ((int64_t)(it.staging_size << 30) >> 30) & ~3ll;
        if (sz > 0) {
            if (sz > 0x100) throw Unreached{"a shape entry's staging over 0x100 bytes"};
            std::vector<uint8_t>& st = B->stagings.emplace_back((size_t)sz);
            if (!go.read(e64(0x50), st.data(), st.size())) throw Missing{"a shape entry's staging [E+0x50] (tag 59)"};
            it.staging = st.data();
        }
    }
    M.items = B->items.data();
    B->records.resize(ns);
    for (uint32_t s = 0; s < ns; s++) {
        B->records[s].dirty = need<uint64_t>(go, u64(0x160) + 0x10ull * s, "the shape records [m+0x160] (tag 59)");
        B->records[s].pending = need<uint8_t>(go, u64(0x160) + 0x10ull * s + 8, "the shape records [m+0x160] (tag 59)");
    }
    M.records = B->records.data();
    // (the shapes' instance lists [m+0x158]: only tested for null and passed to the build)
    B->shapes.resize(ns);
    if (const uint64_t SH = u64(0x158))
        for (uint32_t s = 0; s < ns; s++) B->shapes[s] = reinterpret_cast<void*>(need<uint64_t>(go, SH + 8ull * s, "the shape item pointers [m+0x158] (tag 11)"));
    M.shapes = B->shapes.data();
    // (the materials as region G passes them to ubo_material_copy_write: [[m+0x110] + 8k], else [m+0x108] + 0x80k, each
    // built from tags 78 / 79; one not handed over stays null and is skipped)
    B->materials.assign(M.material_count, nullptr);
    B->mat_index.assign(M.material_count, -1);
    for (uint32_t k = 0; k < M.material_count; k++) {
        uint64_t MA = 0;
        if (const uint64_t mp = u64(0x110)) {
            if (!go.read(mp + 8ull * k, &MA, 8, GuestTag::kMaterialCopy)) MA = 0;
        } else if (const uint64_t ma = u64(0x108))
            MA = ma + 0x80ull * k;
        std::string why;
        BlocksObjects::Mat& x = B->mats.emplace_back();
        if (MA && g_material(go, MA, x, why)) {
            B->materials[k] = &x.mat, B->mat_index[k] = (int)B->mats.size() - 1;
            B->host.materials.push_back(&x.mat);
            g_material_stats.built++;
        } else {
            g_material_stats.missing++, g_material_stats.why[MA ? why : std::string("the material's address")]++;
        }
    }
    M.material_ptrs = B->materials.data();
    // (the skeleton [m+0xf8]: the bone world [S+0x20], bones / records for the billboard writer, the palette inputs)
    if (const uint64_t S = u64(0xf8)) {
        std::array<uint8_t, 0x48> sb{};
        if (!go.read(S, sb.data(), sb.size())) throw Missing{"the skeleton [m+0xf8] (tag 60)"};
        auto s64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &sb[off], 8); return x; };
        const uint64_t R = s64(0);
        std::array<uint8_t, 0x40> rb{};
        if (!R || !go.read(R, rb.data(), rb.size())) throw Missing{"the skeleton's resource [S] (tag 60)"};
        uint16_t nb, smooth, rigid;
        std::memcpy(&nb, &rb[0x38], 2), std::memcpy(&smooth, &rb[0x3a], 2), std::memcpy(&rigid, &rb[0x3c], 2);
        B->world.resize(nb);
        if (nb && !go.read(s64(0x20), B->world.data(), 0x40ull * nb)) throw Missing{"the skeleton's bone world [S+0x20] (tag 60)"};
        B->skel.world = B->world.data();
        std::vector<uint8_t> bb(0x58ull * nb), cb(0x60ull * nb);
        if (nb && go.read(s64(0x10), bb.data(), bb.size()) && go.read(s64(0x18), cb.data(), cb.size())) {
            B->bones.resize(nb), B->brecs.resize(nb);
            for (uint32_t b = 0; b < nb; b++) {
                std::memcpy(&B->bones[b].parent, &bb[0x58ull * b + 0x28], 2), std::memcpy(&B->bones[b].flags, &bb[0x58ull * b + 0x2e], 2);
                std::memcpy(B->brecs[b].direction, &cb[0x60ull * b + 0x30], 8);
            }
            B->skel.bones = B->bones.data(), B->skel.records = B->brecs.data();
        }
        uint64_t TB, IV;
        std::memcpy(&TB, &rb[0x18], 8), std::memcpy(&IV, &rb[0x20], 8);
        B->to_bone.resize((size_t)smooth + rigid), B->inv.resize(smooth);
        const uint64_t bsize = s64(0x40);
        if ((B->to_bone.empty() || go.read(TB, B->to_bone.data(), 2 * B->to_bone.size())) && (!smooth || go.read(IV, B->inv.data(), 0x30ull * smooth))) {
            B->rs.matrixToBone = B->to_bone.data(), B->rs.inverseModel = B->inv.data();
            B->rs.boneCount = nb, B->rs.smoothCount = smooth, B->rs.rigidCount = rigid;
            // (the buffer records [S+0x38], one per ring copy: each mapped to a host block of the flush size)
            if (bsize > 0x100000) throw Unreached{"a skeleton palette block over 1 MiB"};
            bool ok = true;
            for (uint32_t c = 0; c < ncopy; c++) {
                uint8_t flag = 0;
                ok &= go.read(s64(0x38) + 0x48ull * c + 1, &flag, 1);
                B->pblocks.emplace_back((bsize + 3) / 4);
            }
            if (ok) {
                B->world_col.resize(nb);
                if (nb) std::memcpy(B->world_col.data(), B->world.data(), 0x40ull * nb);
                B->pal.Initialize(&B->rs, B->world_col.data(), nullptr, nullptr, nullptr, bsize);
                B->host.palette = &B->pal;
                B->host.palette_blocks = &B->pblocks;
            }
        }
    }
    B->sm.billboard = M.billboard, B->sm.shape_count = M.shape_count, B->sm.skeleton = &B->skel, B->sm.items = B->items.data();
    B->sm.flags = mb[0x150];
    M.shape_model = &B->sm;
    B->host.shape_model = &B->sm;
    pr::EventRecord rec;
    g_blocks = &B->host;
    try {
        pr::cull_cpu_shapes_blocks(M, nullptr, need<uint32_t>(go, m + 0x3bf8, "w[m+0x3bf8] (tag 2)"), v.views.data(), count, g, rec);
    } catch (...) {
        g_blocks = nullptr;
        throw;
    }
    g_blocks = nullptr;
    // (the result: view 0's slot of the current copy for the shapes shape_world_write_units wrote, and the palette)
    PortUnitBlocks& out = g_port_units[inst];
    out = {};
    size_t ci = 0;
    for (uint32_t s = 0; s < ns; s++) {
        const pb::ShapeItem& it = B->items[s];
        if (!it.slots) continue;
        const uint32_t n = it.per_view ? (uint32_t)(it.copy_count ? it.copy_count : 1) * (it.view_stride ? it.view_stride : 1) : ncopy;
        const size_t base = ci;
        ci += n;
        if (cur >= n || B->host.units_mapped.size() <= base + cur || !B->host.units_mapped[base + cur]) continue;
        PortUnitBlocks::Shape& x = out.shapes[(uint16_t)s];
        uint8_t* blk;
        std::memcpy(&blk, reinterpret_cast<const uint8_t*>(it.slots) + 0x48ull * cur + 8, 8);
        std::memcpy(x.block.data(), blk, 0x100);
        x.staging = (uint32_t)(((int64_t)(it.staging_size << 30) >> 30) & ~3ll);
    }
    if (B->host.palette_written && cur < B->pblocks.size()) out.palette = B->pblocks[cur];
    // (each built material's current copy (the ring's copy cur) after ubo_material_copy_write: the c5 the draws bind)
    for (uint32_t k = 0; k < B->mat_index.size(); k++) {
        if (B->mat_index[k] < 0) continue;
        const BlocksObjects::Mat& x = B->mats[(size_t)B->mat_index[k]];
        if (std::find(B->host.materials_failed.begin(), B->host.materials_failed.end(), &x.mat) != B->host.materials_failed.end()) continue;
        if (cur >= x.blocks.size()) continue;
        out.materials[(uint16_t)k].assign(x.blocks[cur].begin(), x.blocks[cur].begin() + (ptrdiff_t)x.mat.block_size);
    }
    g_material_stats.written += B->host.materials_written;
    for (const auto& [fn, n] : B->host.converters_left) {
        char t[96];
        std::snprintf(t, sizeof t, "a param converter %#llx not ported (the material's copy dropped)", (unsigned long long)fn);
        g_material_stats.why[t] += n, g_material_stats.missing += n;
    }
}

/// The instance cull's system words for the present (from the image record and the snapshot)
pc::CullGlobals g_instance_globals;
bool g_instance_globals_ok = false;
void instance_globals(const GuestObjects& go, uint32_t frame) {
    g_instance_globals = {};
    g_instance_globals_ok = false;
    g_instance_globals.frame_parity = frame;
    const uint64_t d = image_address(go, 0x84cb56e0), f = image_address(go, 0x84cb4fa8), l = image_address(go, 0x84cb5a08);
    uint64_t l1 = 0, l2 = 0, l3 = 0;
    pc::LodFlushGlobals& g = g_instance_globals.lod_flush;
    if (!d || !f || !l || !go.read(d, &g.default_alignment_fn, 8) || !go.read(f, &g.field_alignment_fn, 8)) return;
    if (!go.read(l, &l1, 8) || !go.read(l1, &l2, 8) || !go.read(l2 + 0xa0, &l3, 8) || !go.read(l3 + 0x64, &g.lod_member_offset, 4)) return;
    g_instance_globals_ok = true;
}

/// The instance set's per-view cull, called by the view loop through call_instances_view
uint32_t instances_call(void* c, uint32_t entry, pc::ViewCullRecord& r, int32_t count, uint32_t flags, int32_t arena) {
    ViewsObjects& v = *static_cast<ViewsObjects*>(c);
    if (!v.vg) std::abort();
    pc::InstanceCullArgs a;
    a.model = &v.icm, a.self = &v.vm, a.record = &r, a.count = count;
    a.readback = &v.rset, a.cascades = &v.k.cascades, a.flags = flags, a.arena = arena;
    return pc::cull_instances_view_call(entry, a, v.vg->lod, v.cg, v.vg->query);
}

/// The unit's LOD parameters (0x90 bytes at QA)
void lod_params(const GuestObjects& go, uint64_t QA, pl::ModelLodParams& Q, const char* what) {
    std::array<uint8_t, 0x90> qb{};
    if (!go.read(QA, qb.data(), qb.size())) throw Missing{what};
    std::memcpy(&Q.raised_start_lod, &qb[0x38], 4), Q.raise_start = qb[0x3c];
    std::memcpy(&Q.start_coefficient, &qb[0x40], 4), std::memcpy(&Q.max_level_scale, &qb[0x44], 4);
    std::memcpy(Q.max_deviation, &qb[0x48], 60), Q.forced_lod = qb[0x84], Q.kind = qb[0x87];
    std::memcpy(&Q.flags, &qb[0x88], 4);
}

/// A resource load state (0x168 bytes)
const pl::ResourceLoadState* load_state(const GuestObjects& go, uint64_t A, InstanceHost& h) {
    if (!A) return nullptr;
    std::array<uint8_t, 0x168> b{};
    if (!go.read(A, b.data(), b.size())) throw Missing{"a resource load state (0x168 bytes; the instance's [[I+0x18]+0x68] chain)"};
    pl::ResourceLoadState& s = h.states.emplace_back();
    s.unk_04 = b[0x04], s.unk_0e = b[0x0e];
    std::memcpy(&s.state, &b[0x10], 4), std::memcpy(&s.unk_30, &b[0x30], 8);
    s.stage = b[0xdb], s.unk_163 = b[0x163];
    return &s;
}

/// (b2) The instance set's objects for cull_instances_view_call: the set [m+0x48] and its instances as prepare left
/// them (live end +0x24, flags +0x86, +0x78, the world spheres), the rest from the snapshot as at the call
void build_instances(const GuestObjects& go, uint64_t m, const std::array<uint8_t, 0x300>& mb, const CallObjects& o,
                     uint32_t nvi, ViewsObjects& v) {
    auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
    const uint64_t X = u64(0x48);
    std::array<uint8_t, 0xa0> xb{};
    if (!go.read(X, xb.data(), xb.size())) throw Missing{"the instance set [m+0x48] (tag 5)"};
    uint64_t arr;
    std::memcpy(&arr, &xb[0x10], 8);
    const pr::InstanceSet& PS = o.set;   // (as prepare left it)
    pc::InstanceSet& S = v.iset;
    S.instance_count = PS.live_end;
    std::memcpy(&S.view_count, &xb[0x30], 4);
    v.vlists.assign(std::max<uint32_t>(S.view_count, 1u), pc::VisibleList{});
    S.visible_lists = v.vlists.data();
    v.X.instance_count = PS.live_end;
    std::memcpy(v.X.box, PS.box_min, 12), std::memcpy(v.X.box + 3, PS.box_max, 12), std::memcpy(v.X.sphere, PS.sphere, 16);
    v.X.cull_set = &S;
    v.vm.instance_set = &v.X;

    // (the instances k < the live end)
    const uint32_t n = S.instance_count;
    v.iptrs.assign(n, nullptr);
    for (uint32_t k = 0; k < n; k++) {
        const uint64_t I = need<uint64_t>(go, arr + 8ull * k, "the instance pointers (tag 6)");
        std::array<uint8_t, 0xa0> ib{};
        if (!I || !go.read(I, ib.data(), ib.size())) throw Missing{"an instance (tag 7)"};
        InstanceHost& h = v.ihosts.emplace_back();
        h.guest = I;
        pc::Instance& in = h.inst;
        auto i64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &ib[off], 8); return x; };
        in.unk_10 = i64(0x10);
        std::memcpy(&in.lod_nibbles, &ib[0x6c], 4), std::memcpy(&in.view_mask, &ib[0x70], 4);
        in.unk_78 = i64(0x78);
        std::memcpy(&in.unk_80, &ib[0x80], 4), std::memcpy(&in.unk_84, &ib[0x84], 2);
        std::memcpy(&in.flags, &ib[0x86], 2), std::memcpy(&in.unk_88, &ib[0x88], 2);
        in.unk_90 = i64(0x90);
        if (!(PS.flags & pr::InstanceSetFlag::kDone) && k < o.insts.size()) {   // (prepare's writes)
            const pr::SetInstance& si = o.insts[k];
            in.flags = si.flags, in.unk_78 = si.dirty_mask;
            h.sphere = o.inst_spheres[k];
        } else if (!go.read(i64(0x28), h.sphere.data(), 16)) {
            throw Missing{"an instance's world sphere [I+0x28]"};
        }
        in.world_sphere = h.sphere.data();
        // (its view records [I+8] + 0x40 per view index)
        const uint64_t VR = i64(0x08);
        h.records.resize(nvi), h.tails.resize(nvi);
        for (const pc::CullView& w : v.views) {
            const uint64_t ra = VR + 0x40ull * w.view_index;
            std::array<uint8_t, 0x40> rb{};
            if (!VR || !go.read(ra, rb.data(), rb.size())) throw Missing{"an instance's view record [I+8] + 0x40 per view index"};
            pc::InstanceViewRecord& r = h.records[w.view_index];
            uint64_t src;
            std::memcpy(&src, &rb[0], 8);
            if (src == ra + 0x14) r.lod_source = &r.lod;
            else if (src) r.lod_source = &h.forced.emplace_back(need<uint8_t>(go, src, "an instance record's forced LOD byte [R+0]"));
            std::memcpy(&r.visibility_mask, &rb[0x08], 4), std::memcpy(&r.screen_size, &rb[0x0c], 4), std::memcpy(&r.view_depth, &rb[0x10], 4);
            r.lod = rb[0x14], r.occluder_bits = rb[0x15], r.flags = rb[0x16];
            std::memcpy(&r.query_block, &rb[0x18], 8), std::memcpy(&r.query_slot_count, &rb[0x28], 4);
            pc::QueryRecordTail& x = h.tails[w.view_index];
            std::memcpy(&x.previous_block, &rb[0x20], 8), std::memcpy(&x.previous_slot_count, &rb[0x2c], 4);
            std::memcpy(&x.result_sum, &rb[0x30], 8), std::memcpy(&x.result_ratio, &rb[0x38], 4), std::memcpy(&x.readback_frame, &rb[0x3c], 4);
        }
        in.view_records = h.records.data();
        // (the depth bits object [I+0x90] +0x12, read with InstanceFlag::kEntryFrom90)
        if (in.unk_90) {
            h.has_near = true;
            if (in.flags >> pc::InstanceFlag::kEntryFrom90Bit & 1)
                h.near.near_views = need<uint16_t>(go, in.unk_90 + 0x12, "an instance's depth bits [I+0x90] +0x12 (tag 24)");
        }
        // (its buffer [I+0x10], for the LOD flush)
        if (in.unk_10) {
            std::array<uint8_t, 0x90> bb{};
            if (!go.read(in.unk_10, bb.data(), bb.size())) throw Missing{"an instance's buffer [I+0x10] (0x90 bytes)"};
            uint64_t vt, pool;
            std::memcpy(&vt, &bb[0], 8), std::memcpy(&pool, &bb[0x30], 8);
            h.buffer_vt.alignment = need<uint64_t>(go, vt + 0x28, "an instance buffer's vtable slot [[I+0x10]]+0x28");
            pc::LodBuffer& B = h.buffer;
            B.vtable = &h.buffer_vt;
            std::memcpy(&B.pool_offset, &bb[0x20], 8), std::memcpy(&B.element_size, &bb[0x40], 4);
            std::memcpy(&B.unk_48, &bb[0x48], 2), B.unk_4a = bb[0x4a], std::memcpy(&B.field_alignment, &bb[0x88], 4);
            B.pool = pool ? &v.host_pool : nullptr;
            // (a host mapping covering the element the flush writes: slot ((h88 >> 2) & 3) · h84 + (h88 & 3))
            const uint32_t a = B.vtable->alignment == v.cg.lod_flush.default_alignment_fn ? 0x100u
                               : B.vtable->alignment == v.cg.lod_flush.field_alignment_fn ? std::max<uint32_t>(B.field_alignment, 1u)
                                                                                         : 0x100u;   // (other: call_alignment throws)
            const uint64_t stride = ((uint64_t)B.element_size + a - 1) / a * a + a;
            const uint64_t slot = ((uint64_t)(in.unk_88 >> 2 & 3)) * in.unk_84 + (in.unk_88 & 3);
            h.buffer_map.assign(stride * (slot + 1) + v.cg.lod_flush.lod_member_offset + 4, 0);
            B.cpu_map = h.buffer_map.data();
        }
        // (the LOD subject's resource [I+0x18], as choose_instance_lod walks it)
        const uint64_t RA = i64(0x18);
        if (!RA) throw Unreached{"an instance without a resource [I+0x18]"};
        in.resource = &h.res;
        const uint64_t SA = need<uint64_t>(go, RA + 0x68, "an instance resource's slot [[I+0x18]+0x68]");
        if (SA) {
            std::array<uint8_t, 0x40> sb{};
            if (!go.read(SA, sb.data(), sb.size())) throw Missing{"a resource slot (0x40 bytes)"};
            h.res.slot = &h.slot;
            uint64_t OA, HA;
            std::memcpy(&OA, &sb[0], 8), std::memcpy(&HA, &sb[8], 8), std::memcpy(&h.slot.status, &sb[0x3c], 4);
            if (OA) {
                h.slot.owner = &h.owner;
                h.loaded = need<uint8_t>(go, need<uint64_t>(go, OA + 0xa0, "a resource owner +0xa0"), "a resource owner's loaded byte [[O+0xa0]]");
                h.owner.loaded = &h.loaded;
                if (h.loaded && HA) {
                    std::array<uint8_t, 0x40> hb{};
                    if (!go.read(HA, hb.data(), hb.size())) throw Missing{"a resource handle (0x40 bytes)"};
                    h.slot.handle = &h.handle;
                    pl::ResourceHandle& H = h.handle;
                    uint64_t UA, st, dp;
                    std::memcpy(&UA, &hb[0], 8), H.flags = hb[8], std::memcpy(&st, &hb[0x10], 8);
                    std::memcpy(&H.unk_18, &hb[0x18], 4), std::memcpy(&H.unk_20, &hb[0x20], 8);
                    std::memcpy(&H.dependency_count, &hb[0x30], 4), std::memcpy(&dp, &hb[0x38], 8);
                    H.state = load_state(go, st, h);
                    if (H.dependency_count < 0 || H.dependency_count > 4096) throw Unreached{"a resource handle's dependency count"};
                    h.deps.resize(H.dependency_count);
                    for (int32_t d = 0; d < H.dependency_count; d++) {
                        std::array<uint8_t, 0x28> db{};
                        if (!go.read(dp + 0x28ull * d, db.data(), db.size())) throw Missing{"a resource dependency (0x28 bytes)"};
                        pl::ResourceDependency& D = h.deps[d];
                        uint64_t ds;
                        D.flags = db[0], std::memcpy(&ds, &db[8], 8), std::memcpy(&D.unk_10, &db[0x10], 4), std::memcpy(&D.unk_18, &db[0x18], 8);
                        D.state = load_state(go, ds, h);
                    }
                    H.dependencies = h.deps.data();
                    if (UA) {
                        H.unit = &h.unit;
                        const uint64_t PA = need<uint64_t>(go, UA + 0x78, "a resource's unit +0x78");
                        if (PA) {
                            h.unit.params = &h.up;
                            const uint64_t QA = need<uint64_t>(go, PA + 0x18, "a resource unit's parameters [[U+0x78]+0x18]");
                            if (QA) {
                                lod_params(go, QA, h.Q, "a resource unit's LOD parameters (0x90 bytes)");
                                h.up.lod = &h.Q;
                            }
                        }
                    }
                }
            }
        }
        g_instance_hosts[&in] = &h;
        v.iptrs[k] = &in;
    }
    S.instances = v.iptrs.data();

    // (the model fields the instance cull reads)
    v.itables.assign(0x100ull * nvi, 0);
    const uint64_t LB = u64(0x40);
    for (const pc::CullView& w : v.views)
        if (!go.read(LB + 0x100ull * w.view_index, v.itables.data() + 0x100ull * w.view_index, 0x100)) throw Missing{"a LOD block [m+0x40] (tag 4)"};
    v.cip.camera_index = v.params.camera_index;
    pc::InstanceCullModel& M = v.icm;
    M.query_flags = v.vm.query_flags, M.lod_count = v.vm.lod_count, M.params = &v.cip;
    M.lod_tables = v.itables.data(), M.instance_set = &S, M.lod_owner = v.vm.lod_owner, M.query_object = &v.vm;
    v.rset.record_count = v.k.readback_count, v.rset.records = v.k.readback;
    v.hooks.instances = &instances_call, v.hooks.instances_ctx = &v;
}

void build_views(const GuestObjects& go, const SceneInputs& scene, uint64_t m, uint64_t views, uint32_t count, uint64_t ctx,
                 uint32_t index, const CallObjects& o, const EngineOccluder* occ, ViewsObjects& v) {
    std::array<uint8_t, 0x300> mb{};
    if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
    auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
    const uint32_t F = o.fr.flags & 0xffff;
    if (o.model.state & (pc::ModelQueryFlag::kMoveSphere | pc::ModelQueryFlag::kMoveBox))
        throw Unreached{"the query object's gate and adjust ([m+0x90], h[m+0x12] bits 2 / 3)"};
    // (the views and their cameras)
    v.views.resize(count);
    for (uint32_t i = 0; i < count; i++) {
        const uint64_t V = views + 0x830ull * i;
        std::array<uint8_t, 0x830> b{};
        if (!go.read(V, b.data(), b.size())) throw Missing{"a view (tag 15)"};
        pc::CullView& w = v.views[i];
        std::memcpy(&w.view_index, &b[0], 2), w.flags = b[2], w.unk_03 = b[3];
        std::memcpy(&w.near_flag_depth, &b[4], 4), std::memcpy(&w.view_depth_limit, &b[8], 4), std::memcpy(&w.cull_bits, &b[0x10], 4);
        std::array<const pc::ViewCamera*, 28>& cp = v.cam_ptrs.emplace_back();
        for (int k2 = 0; k2 < 28; k2++) {
            uint64_t C;
            std::memcpy(&C, &b[0x18 + 8 * k2], 8);
            cp[k2] = nullptr;
            if (C) {
                try {
                    cp[k2] = camera(go, C, v);
                } catch (const Missing&) {   // (a slot the loop does not read: left null, the read below throws)
                }
            }
        }
        w.cameras = cp.data();
        w.second_camera = cp[3];
        uint64_t O;
        std::memcpy(&O, &b[0x818], 8);
        if (w.view_index == 0) g_main_occluder = O;
        if (F >> pc::CullFlag::kOccluderBit & 1) {
            if (!O) w.occluder = nullptr;
            else if (!occ || w.view_index != 0) throw Missing{"the view's occluder [V+0x818] (SceneInputs::engine_occluder, view 0's)"};
            else if ((uint32_t)occ->o.projection_mode >= 3) throw Unreached{"an occluder projection mode b[O+0x6de] >= 3 (the stale rectangle)"};
            else w.occluder = &occ->o;
        }
    }
    // (the model-level fields)
    const uint64_t P = u64(0x38);
    std::array<uint8_t, 0x40> pb{};
    if (!go.read(P, pb.data(), pb.size())) throw Missing{"the pass bits [m+0x38] (tag 3)"};
    v.params.camera_index = pb[0x22], v.params.lod_bias = pb[0x23], v.params.flags = pb[0x24];
    v.params.cull_bits = o.bits.view_flags;   // (+0x2c as prepare left it)
    v.params.unk_31 = pb[0x31];
    for (const pc::CullView& w : v.views)
        if (!w.cameras[v.params.camera_index]) throw Missing{"the model's camera record [V+0x18+8k] (tag 16)"};
    pc::ViewsModel& M = v.vm;
    M.self = &v.vm;
    M.flags = o.model.cull_flags, M.query_flags = o.model.state, M.lod_count = mb[0x17];
    M.params = &v.params;
    // (the LOD blocks [m+0x40] + 0x100 per view index)
    uint32_t nvi = 0;
    for (const pc::CullView& w : v.views) nvi = std::max<uint32_t>(nvi, (uint32_t)w.view_index + 1);
    v.blocks.resize(nvi);
    const uint64_t LB = u64(0x40);
    for (const pc::CullView& w : v.views) {
        const uint64_t T = LB + 0x100ull * w.view_index;
        std::array<uint8_t, 0x100>& tb = v.lod_bytes.emplace_back();
        if (!LB || !go.read(T, tb.data(), tb.size())) throw Missing{"a LOD block [m+0x40] (tag 4)"};
        pc::ModelLodBlock& B = v.blocks[w.view_index];
        B.lod_table = tb.data();
        pc::InstanceViewRecord& r = B.record;
        uint64_t src;
        std::memcpy(&src, &tb[0x50], 8);
        if (src == T + 0x64) r.lod_source = &r.lod;
        else if (src) r.lod_source = &v.forced_lods.emplace_back(need<uint8_t>(go, src, "a LOD block's forced LOD byte [T+0x50]"));
        std::memcpy(&r.visibility_mask, &tb[0x58], 4), std::memcpy(&r.screen_size, &tb[0x5c], 4), std::memcpy(&r.view_depth, &tb[0x60], 4);
        r.lod = tb[0x64], r.occluder_bits = tb[0x65], r.flags = tb[0x66];
        std::memcpy(&r.query_block, &tb[0x68], 8), std::memcpy(&r.query_slot_count, &tb[0x78], 4);
        pc::QueryRecordTail& x = B.query_tail;
        std::memcpy(&x.previous_block, &tb[0x70], 8), std::memcpy(&x.previous_slot_count, &tb[0x7c], 4);
        std::memcpy(&x.result_sum, &tb[0x80], 8), std::memcpy(&x.result_ratio, &tb[0x88], 4), std::memcpy(&x.readback_frame, &tb[0x8c], 4);
    }
    M.lod_blocks = v.blocks.data();
    if (u64(0x50)) M.near_view_bits = &v.near;
    if (!o.model.sphere) throw Missing{"the model sphere"};
    std::memcpy(v.sphere.data(), o.model.sphere, 16);   // (as prepare left it)
    M.sphere = v.sphere.data();
    // (the LOD owner S = [m+0x88]: its vfuncs at its vtable, the scene's parameter node and LOD words)
    if (const uint64_t SA = u64(0x88)) {
        bool slots = false;   // (tag 10's record {u64 S, its vtable +0x0 / +0x8 as guest code addresses})
        for (const GuestObjects::Range* r : go.records(GuestTag::kLodOwner)) {
            uint64_t w[3];
            if (r->bytes.size() < sizeof w) continue;
            std::memcpy(w, r->bytes.data(), sizeof w);
            if (w[0] == SA) v.svt.vfunc0 = w[1], v.svt.vfunc1 = w[2], slots = true;
        }
        if (!slots) throw Missing{"the LOD owner's vtable slots (tag 10's record)"};
        pl::SceneLodSettings& S = v.S;
        S.vtable = &v.svt;
        const uint64_t d50 = need<uint64_t>(go, SA + 0xd50, "the LOD owner's +0xd50..+0xe40");
        const uint64_t N = d50 ? need<uint64_t>(go, d50 + 0x150, "the LOD owner's parameter objects [S+0xd50]+0x150") : 0;
        if (N) {
            std::array<uint8_t, 0x60> nb{};
            if (!go.read(N, nb.data(), nb.size())) throw Missing{"the ModelLodParam node (0x60 bytes)"};
            port::param::ParamNode& n = v.node;
            std::memcpy(&n.has_parent, &nb[0x10], 8), std::memcpy(&n.link_generation, &nb[0x20], 4);
            if (n.has_parent) throw Unreached{"the ModelLodParam node's parent walk"};
            std::memcpy(&n.fovy_scale, &nb[0x40], 4), std::memcpy(&n.max_level_dist_scale, &nb[0x50], 4), std::memcpy(&n.static_offset, &nb[0x54], 4);
            n.own_static_offset = nb[0x5a], n.own_fovy_scale = nb[0x5b], n.own_max_level_dist_scale = nb[0x5d];
            v.sp.model_lod_param = &n;
        }
        if (d50) S.params = &v.sp;
        S.distance_offset = need<float>(go, SA + 0xd84, "the LOD owner's +0xd50..+0xe40");
        S.fovy = need<float>(go, SA + 0xd88, "the LOD owner's +0xd50..+0xe40");
        S.distance_limit = need<float>(go, SA + 0xd8c, "the LOD owner's +0xd50..+0xe40");
        S.start_scale = need<float>(go, SA + 0xd90, "the LOD owner's +0xd50..+0xe40");
        S.render_flags = need<uint64_t>(go, SA + 0xe20, "the LOD owner's +0xd50..+0xe40");
        S.lod_flags = need<uint32_t>(go, SA + 0xe30, "the LOD owner's +0xd50..+0xe40");
        S.forced_max_kinds = need<uint8_t>(go, SA + 0xe36, "the LOD owner's +0xd50..+0xe40");
        S.screen_height = need<float>(go, SA + 0x1510, "the LOD owner's +0x1510..+0x1528");
        S.screen_scale = need<float>(go, SA + 0x1514, "the LOD owner's +0x1510..+0x1528");
        for (int i = 0; i < 4; i++) S.kind_size_factor[i] = need<float>(go, SA + 0x1518 + 4 * i, "the LOD owner's +0x1510..+0x1528");
        M.lod_owner = &S;
    }
    // (the unit's LOD parameters [[m+0x78]+0x18])
    if (const uint64_t U = u64(0x78)) {
        const uint64_t QA = need<uint64_t>(go, U + 0x18, "the unit's parameters [m+0x78] (+0x18)");
        if (QA) {
            std::array<uint8_t, 0x90> qb{};
            if (!go.read(QA, qb.data(), qb.size())) throw Missing{"the unit's LOD parameters [[m+0x78]+0x18] (0x90 bytes)"};
            pl::ModelLodParams& Q = v.Q;
            std::memcpy(&Q.raised_start_lod, &qb[0x38], 4), Q.raise_start = qb[0x3c];
            std::memcpy(&Q.start_coefficient, &qb[0x40], 4), std::memcpy(&Q.max_level_scale, &qb[0x44], 4);
            std::memcpy(Q.max_deviation, &qb[0x48], 60), Q.forced_lod = qb[0x84], Q.kind = qb[0x87];
            std::memcpy(&Q.flags, &qb[0x88], 4);
            v.up.lod = &Q;
        }
        v.unit.params = &v.up;
        M.unit = &v.unit;
    }
    // (the query objects: the shape items +0x24 / +0x28)
    const size_t ns = o.shape_ptrs.size();
    v.items.resize(ns);
    const uint64_t items = u64(0x158);
    for (size_t i = 0; i < ns; i++) {
        const uint64_t SI = need<uint64_t>(go, items + 8 * i, "the shape item pointers [m+0x158] (tag 11)");
        if (!SI) throw Unreached{"a null shape item as a query object"};
        v.items[i].passed_views = need<uint32_t>(go, SI + 0x24, "a shape item (tag 12)");
        v.items[i].passed_views_second = need<uint32_t>(go, SI + 0x28, "a shape item (tag 12)");
    }
    // (the calc context K: the read-back records, the cascade context)
    pc::CullCalc& K = v.k;
    K.self = &K;
    K.readback_count = need<uint32_t>(go, ctx + 0x130, "the context +0x130 (tag 17)");
    const uint64_t RB = need<uint64_t>(go, ctx + 0x138, "the context +0x138 (tag 17)");
    v.rb.resize(std::max<uint32_t>(K.readback_count, 1));
    for (const pc::CullView& w : v.views) {
        const uint32_t ri = K.readback_count > w.view_index ? w.view_index : 0;
        const uint64_t R = RB + 0x5548ull * ri;
        pc::ReadbackRecord& r = v.rb[ri];
        r.flags = need<uint16_t>(go, R + 0x54dc, "a read-back record +0x54d0 (tag 18)");
        if (ri == 0) g_view0_word = r.flags, g_view0_word_set = true;
        r.queue_index = need<uint8_t>(go, R + 0x54e1, "a read-back record +0x54d0 (tag 18)");
        if ((pc::kReadbackRequested & ~(uint32_t)r.flags) == 0) {
            const uint64_t qa = need<uint64_t>(go, R + 0x54e8, "a read-back record +0x54d0 (tag 18)") + 0x18ull * r.queue_index;
            v.rq.resize(r.queue_index + 1u);
            pc::ReadbackQueue& q = v.rq[r.queue_index];
            // STOPGAP(views-readback-queue): the queue entry is unreadable in the game (tag 18); hr's own queue then,
            // empty with room for every subject (the entries are the cull's output; no record field reads them)
            if (!go.read(qa, &q.capacity, 4) || !go.read(qa + 0x10, &q.counter, 4)) q.capacity = 1u << 16, q.counter = 0;
            q.entries = v.rq_entries.emplace_back(std::min<uint32_t>(q.capacity, 1u << 16)).data();
            if (q.capacity > (1u << 16)) throw Unreached{"a read-back queue over 65536 entries"};
            r.queues = &v.rq.front();
        }
    }
    K.readback = v.rb.data();
    if (index & 8) {   // (the cascade context, read by the cascade masks only: index bit 3)
        K.cascades.set_count = need<uint32_t>(go, ctx + 0xae0 + 0x278, "the context +0xae0 (tag 17)");
        for (int i = 0; i < 32; i++) v.skip[i] = need<float>(go, ctx + 0xae0 + 0x2a8 + 4 * i, "the context +0xae0 (tag 17)");
        K.cascades.skip_limits = v.skip.data();
        const SceneInputs::SunShadowRecord* sr = scene.sun_shadow_record();
        if (sr)   // (the limits of cascades k < F+0x250: the split update's, through the record; the rest as handed over)
            for (int32_t k = 0; k < sr->cascade_count && k < 16; k++) v.skip[2 * k] = sr->skip_limit[k];
        for (const pc::CullView& w : v.views)
            if (K.cascades.set_count > w.view_index && w.view_index != 0) throw Missing{"the cascade set of a view other than 0"};
        if (sr) {
            pc::CascadeSet& C = v.cset;
            C.box_test_fn = sr->box_fn, C.box_test_adj = sr->box_adj, C.sphere_test_fn = sr->sphere_fn, C.sphere_test_adj = sr->sphere_adj;
            if ((sr->box_adj >> 1) || (sr->sphere_adj >> 1)) throw Unreached{"a cascade test member pointer with a this adjustment"};
            C.box_test_this = C.sphere_test_this = &C;
            C.cascade_count = (uint32_t)sr->cascade_count;
            v.cplanes.resize(sr->records.size());
            for (size_t c = 0; c < sr->records.size(); c++) v.cplanes[c].plane_count = (uint32_t)sr->records[c].plane_count, v.cplanes[c].planes = sr->records[c].planes;
            C.planes_count = (uint32_t)std::min<size_t>(sr->planes_count, v.cplanes.size());
            C.cascade_planes = v.cplanes.data();
            K.cascades.sets = &C;
            v.hooks.sphere_resolved = sr->sphere_resolved, v.hooks.box_resolved = sr->box_resolved;
        } else if ((index & 8) && !(index & 32)) {
            throw Missing{"the cascade set (SceneInputs::sun_shadow_record)"};
        }
    }
    v.hooks.self = &v.vm, v.hooks.items = &v.items;
    if (o.model.instance_set) build_instances(go, m, mb, o, nvi, v);
    v.recs.resize(count + 1u);
}



/// (b2) The adapter's own query pool for the present: STOPGAP(views-query-pool). Initialised from the engine's pool
/// (P = [g_84ea2cc8], g_84ea2cc8 = [g_84cb5640]; 0x140 bytes; its block ring [P+0x130] 0x80 x w[P+0x128] and flags [P+0x70] w[P+0x68]
/// bytes where handed over, else zero) as at the present's first call, then hr's own through the present: the rotations
/// of every call run on it. Its outputs (the handles and slot counts T+0x68..+0x8f, the shape items' passed_views) are
/// not checked in the game; the reports read back are zero (a host mapping of the ring's slots)
struct HostQuery : pc::BookkeepingHooks {
    static constexpr uint64_t kPoolSlot = 0x84ea2cc8, kFrameSlot = 0x84ca6db8;
    pc::QueryPool pool;
    std::vector<pc::QueryBlock> ring;
    std::vector<uint8_t> flags;
    std::vector<uint8_t> reports;
    pc::GpuMemoryPool memory;
    uint32_t live = 0;
    pc::QueryAllocGlobals alloc;
    uint64_t ring_address = 0;
    std::string missing;   // (non-empty: not built, the reason)

    int32_t call_alignment(uint64_t, const pc::LodBuffer&) override { throw Unreached{"BookkeepingHooks::call_alignment"}; }
    uint32_t memory_pool_flags(const pc::GpuMemoryPool&) override { return 0; }
    void memory_pool_flush(const pc::GpuMemoryPool&, uint64_t, uint64_t) override {}
    void memory_pool_invalidate(const pc::GpuMemoryPool&, uint64_t, uint64_t) override {}
    void buffer_finalize(pc::QueryBlock&) override {}
    void builder_set_device(uint64_t) override {}
    void builder_set_defaults() override {}
    void builder_set_storage(const pc::GpuMemoryPool*, uint64_t, uint32_t) override {}
    void buffer_initialize(pc::QueryBlock&) override {}
    uint64_t tls_value(uint32_t) override { return 0; }
    int32_t core_number() override { return 0; }

    void build(const GuestObjects& go, pc::QueryGlobals& g) {
        std::array<uint8_t, 0x140> b{};
        uint64_t PA = 0;   // (P = [g_84ea2cc8]: cull_cpu_shapes 0x8009e658..0x8009e660 loads [[g_84cb5640]])
        const uint64_t pool_slot = image_address(go, kPoolSlot), frame_slot = image_address(go, kFrameSlot);
        if (!pool_slot || !frame_slot) {
            missing = "the image record (tag 52: the image globals' host addresses)";
            return;
        }
        if (!go.read(pool_slot, &PA, 8) || !PA || !go.read(PA, b.data(), b.size())) {
            missing = "the query pool [g_84ea2cc8] (0x140 bytes, at the present's first call)";
            return;
        }
        uint64_t f1 = 0, f2 = 0;   // (w[[[g_84ca6db8]]+0xc]: CullGlobals::frame_parity's chain)
        if (!go.read(frame_slot, &f1, 8) || !f1 || !go.read(f1, &f2, 8) || !f2 || !go.read(f2 + 0xc, &alloc.frame, 4)) {
            missing = "the frame word w[[[g_84ca6db8]]+0xc]";
            return;
        }
        auto rd = [&](size_t o, auto& v) { std::memcpy(&v, &b[o], sizeof v); };
        pc::QueryPool& P = pool;
        rd(0x08, P.capacity), rd(0x0c, P.frame_cursor), rd(0x18, P.cursor), rd(0x20, P.allocated_slots);
        rd(0x30, P.source.base_offset);
        rd(0x68, P.flag_capacity), rd(0xd8, P.block_ring_size), rd(0xdc, P.block_mark), rd(0xe8, P.block_index);
        rd(0xec, P.status), rd(0xf0, P.allocation_count), rd(0x128, P.block_count), rd(0x138, P.frame_slot);
        uint64_t fa, ra;
        rd(0x70, fa), rd(0x130, ra);
        if (P.block_count > (1u << 16) || P.flag_capacity > (1u << 20) || P.capacity > (1u << 20)) {
            missing = "a query pool larger than the adapter's limits";
            return;
        }
        flags.assign(P.flag_capacity, 0);
        if (fa) go.read(fa, flags.data(), flags.size());
        P.flags = fa ? flags.data() : nullptr;
        reports.assign((size_t)P.capacity * 0x20 + 0x60, 0);
        memory.cpu_map = reports.data();
        P.source.base_offset = 0, P.source.memory = &memory;   // (the reports: offsets into the host mapping)
        ring.assign(P.block_count, pc::QueryBlock{});
        ring_address = ra;
        for (uint32_t i = 0; i < P.block_count; i++) {
            pc::QueryBlock& B = ring[i];
            B.report_source = &P.source, B.memory = &memory;
            std::array<uint8_t, 0x80> q{};
            if (!ra || !go.read(ra + 0x80ull * i, q.data(), q.size())) continue;
            std::memcpy(&B.report_bytes, &q[0x08], 4), std::memcpy(&B.slots_per_row, &q[0x0c], 2);
            B.unk_0e = q[0x0e], B.row = q[0x0f], B.state = q[0x11];
            std::memcpy(&B.flag_count, &q[0x18], 4), std::memcpy(&B.slot_total, &q[0x28], 4), std::memcpy(&B.issue_frame, &q[0x2c], 4);
            std::memcpy(&B.report_offset, &q[0x30], 8), std::memcpy(&B.pool_word, &q[0x38], 4);
            uint64_t sf;
            std::memcpy(&sf, &q[0x20], 8);
            B.slot_flags = fa && sf >= fa && sf < fa + flags.size() ? flags.data() + (sf - fa) : nullptr;
            if (B.report_offset + (uint64_t)B.report_bytes > reports.size()) B.report_offset = 0;   // (an offset outside the host mapping)
        }
        P.blocks = ring.data();
        alloc.live_buffers = &live;
        g.frame = alloc.frame, g.pool = &P, g.alloc = &alloc, g.hooks = this;
    }
};

/// (b2) The view loop's counts
struct Tally2 {
    size_t run = 0, one_call = 0, checked = 0, equal = 0, member_same = 0, member_differ = 0, logged = 0;
    std::map<std::string, int> left;
};

/// (b2) The view loop of one call after its prepare, and its check
// ---- region E1, the env cube faces (cull_cpu_shapes_cube_faces) ----------------------------------------------------
// The face set as env_cube_frame_setup 0x8035d6a0 leaves it for the frame's culls (env/cube_frame_setup.h steps 1 and 6):
// the faces w[M+0xf18], the LOD limit w[M+0xf1c], the face cameras [M+0xf20 + 8k], the record counter &M+0x18 (set to 0),
// the record buffer &M+0x30 (+8 capacity, +0x10 records), the key lists &M+0x48 / &M+0x148 (their counts +0x2c reset,
// step 1). The inputs are the snapshot's (GuestTag::kCubeFaceSet, at the frame's first cull call); the records, counter
// and lists are hr's own (the region's output). The key lists are the cube queues the pass setup cuts into the probe
// set's jobs (pass_setup.h, queue X+0x48 + 0x100 (i & 1)).
struct CubeSetHost {
    uint64_t M = 0;
    pc::CubeFaceSet set;
    std::deque<pc::CubeFaceCamera> cams;
    int32_t counter = 0;
    pc::CubeRecordBuffer buf;
    std::vector<pc::CubeShadowRecord> recs;
    pc::CubeKeyList lists[2];
    std::vector<pc::CubeShadowRecord*> entries[2];
    uint64_t list_guest[2] = {};
    pr::CubeCaptureState state;
    pr::CubeCaptureContext ctx;
};
/// A model as region E1 reads it (its shapes by index)
struct CubeModelHost {
    pc::CubeModelVtable vt;
    pc::QueryObjectVtable qvt;
    pc::CubeModel model;
    pc::CubeModelParams params;
    std::vector<uint8_t> mats;
    std::vector<uint16_t> indices;
    pc::InstanceSetBounds iset;
    std::array<float, 4> sphere{};
    std::deque<pc::CubeShape> shapes;
    std::deque<pc::ShapeKeySource> keys;
    std::deque<pc::CubeShapeVtable> svts;
    std::vector<const pc::CubeShape*> shape_ptrs;
};
std::unique_ptr<CubeSetHost> g_cube;
std::string g_cube_why;
std::deque<std::unique_ptr<CubeModelHost>> g_cube_models;
std::map<const pc::CubeShape*, uint64_t> g_cube_shape_si;   // (a shape's guest SI)
thread_local bool g_cube_active = false;
struct CubeTally {
    size_t run = 0, with_records = 0;
    std::map<std::string, int> left;
} g_cube_tally;
std::map<uint64_t, std::vector<pr::ShapeListRecord>> g_cube_queue_records;   // (guest queue -> E2's items' records)
std::map<uint64_t, size_t> g_cube_queue_dropped;

void cube_set_build(const GuestObjects& go, uint64_t ctx) {
    g_cube.reset();
    g_cube_why.clear();
    auto c = std::make_unique<CubeSetHost>();
    auto rd = [&](uint64_t a, void* out, size_t n, const char* what) {
        if (!go.read(a, out, n, GuestTag::kCubeFaceSet)) throw Missing{what};
    };
    try {
        uint64_t sp = 0, M = 0;
        rd(ctx + 0x2f08, &sp, 8, "the calc context's [ctx+0x2f08] (tag 86)");
        if (sp) rd(sp + 0x540, &c->state.capturing, 1, "[[ctx+0x2f08]+0x540] (tag 86)");
        rd(ctx + 0x30f0, &M, 8, "the calc context's [ctx+0x30f0] (tag 86)");
        c->ctx.state = &c->state;
        if (!M) {
            g_cube = std::move(c);
            return;
        }
        c->M = M;
        pc::CubeFaceSet& s = c->set;
        rd(M + 0xf18, &s.face_count, 4, "the cube manager M (tag 86)"), rd(M + 0xf1c, &s.lod_limit, 4, "the cube manager M (tag 86)");
        if (s.face_count > 64) throw Unreached{"more than 64 cube faces"};
        for (int32_t k = 0; k < s.face_count; k++) {
            uint64_t ca = 0;
            rd(M + 0xf20 + 8ull * k, &ca, 8, "the cube manager M (tag 86)");
            pc::CubeFaceCamera& fc = c->cams.emplace_back();
            const char* cw = "a cube face camera [M+0xf20+8k] 0x268 (tag 86)";
            rd(ca + 0x8, fc.side_planes, 0x40, cw), rd(ca + 0x108, fc.view_columns, 0x40, cw);
            rd(ca + 0x1c8, &fc.near_distance, 4, cw), rd(ca + 0x1cc, &fc.far_distance, 4, cw);
            rd(ca + 0x1f0, &fc.world_bounds, sizeof fc.world_bounds, cw);
            s.face_cameras[k] = &fc;
        }
        uint64_t B = 0;
        rd(M + 0xf18 + 0x210, &B, 8, "the cube manager M (tag 86)");
        rd(B + 8, &c->buf.capacity, 4, "the cube record buffer (tag 86)");
        c->recs.resize((size_t)std::max<int32_t>(c->buf.capacity, 1));
        c->buf.records = c->recs.data();
        s.record_counter = &c->counter, s.record_buffer = &c->buf;
        for (int k = 0; k < 2; k++) {
            rd(M + 0xf18 + 0x218 + 8ull * k, &c->list_guest[k], 8, "the cube manager M (tag 86)");
            c->entries[k].resize(c->recs.size());
            c->lists[k].entries = c->entries[k].data();
            s.key_lists[k] = &c->lists[k];
        }
        c->ctx.face_set = &c->set;
        g_cube = std::move(c);
    } catch (const Missing& e) {
        g_cube_why = "not handed over: " + e.what;
    } catch (const Unreached& e) {
        g_cube_why = std::string("not adapted: ") + e.hook;
    }
}

/// (b4) region E1 for the model m after its view loop (views_result: the loop's result)
void e1_run(const GuestObjects& go, uint64_t m, const CallObjects& o, const ModelClass& cls, uint32_t views_result,
            const std::map<uint64_t, ItemClass>& classes, const pr::ShapeListGlobals& e2g) {
    if (!g_cube) {
        g_cube_tally.left[g_cube_why.empty() ? std::string("no face set") : g_cube_why]++;
        return;
    }
    auto h = std::make_unique<CubeModelHost>();
    try {
        std::array<uint8_t, 0x300> mb{};
        if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
        auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
        pc::CubeModel& M = h->model;
        if (!cls.has_cube_cull) throw Missing{"the model's vfunc +0x258 (record tag 49, word 19)"};
        h->vt.shape_at = cls.slot[4], h->vt.cube_cull = cls.cube_cull;
        M.vtable = &h->vt;
        std::memcpy(&M.query_flags, &mb[0x12], 2), M.lod_count = mb[0x17], std::memcpy(&M.shape_count, &mb[0x24], 2);
        h->indices.resize(M.shape_count);
        for (uint32_t k = 0; k < M.shape_count; k++) h->indices[k] = need<uint16_t>(go, u64(0x30) + 2ull * k, "the shape indices [m+0x30] (tag 55)");
        M.shape_indices = h->indices.data();
        const uint64_t P = u64(0x38);
        std::array<uint8_t, 0x40> pb{};
        if (!go.read(P, pb.data(), pb.size())) throw Missing{"the pass bits [m+0x38] (tag 3)"};
        uint64_t ma;
        std::memcpy(&ma, &pb[8], 8), std::memcpy(&h->params.cube_lists, &pb[0x18], 4), h->params.flags = pb[0x24];
        const size_t nm = o.mats.size();
        h->mats.resize(std::max<size_t>(nm, 1) * pc::kMaterialStride);
        if (nm && !go.read(ma, h->mats.data(), nm * pc::kMaterialStride)) throw Missing{"the materials [P+8] (tag 19)"};
        h->params.materials = h->mats.data();
        M.params = &h->params;
        if (const uint64_t X = u64(0x48)) {
            if (!go.read(X + 0x74, h->iset.box_min, 12) || !go.read(X + 0x80, h->iset.box_max, 12)) throw Missing{"the instance set [m+0x48] (tag 5)"};
            M.instance_set = &h->iset;
        }
        const uint64_t SP = u64(0x60);
        if (SP == m + 0x68) std::memcpy(h->sphere.data(), &mb[0x68], 16);
        else if (!SP || !go.read(SP, h->sphere.data(), 16)) throw Missing{"the model sphere [m+0x60] (tag 9)"};
        M.sphere = h->sphere.data();
        h->qvt.adjust = cls.sink[0], h->qvt.gate = cls.sink[1];
        M.query_vtable = &h->qvt, M.query_object = &h->model;
        uint16_t max_idx = 0;
        for (uint16_t ix : h->indices) max_idx = std::max(max_idx, ix);
        h->shape_ptrs.assign(M.shape_count ? max_idx + 1u : 0u, nullptr);
        for (uint16_t ix : h->indices) {
            if (h->shape_ptrs[ix]) continue;
            const uint64_t SI = need<uint64_t>(go, u64(0x158) + 8ull * ix, "the shape item pointers [m+0x158] (tag 11)");
            std::array<uint8_t, 0x90> b{};
            if (!SI || !go.read(SI, b.data(), b.size())) throw Missing{"a shape item (tag 12)"};
            uint64_t vt, sl;
            std::memcpy(&vt, &b[0], 8), std::memcpy(&sl, &b[0x68], 8);
            const auto ic = classes.find(vt);
            if (ic == classes.end()) throw Missing{"a shape item's class slots (record tag 53)"};
            pc::CubeShapeVtable& sv = h->svts.emplace_back();
            sv.key_middle = ic->second.vt.pass_word;
            pc::CubeShape& s = h->shapes.emplace_back();
            s.vtable = &sv, s.model = &h->model;
            std::memcpy(&s.material_index, &b[0x1a], 2), std::memcpy(&s.unk_1e, &b[0x1e], 2), s.unk_20 = b[0x20], std::memcpy(&s.unk_22, &b[0x22], 2);
            pc::ShapeKeySource& ks = h->keys.emplace_back();
            if (sl) ks.key_middle = need<int32_t>(go, sl + 0x1f8, "a shape item's slots [SI+0x68] (tag 21)");
            s.key_source = &ks;
            if (nm && s.material_index >= nm) throw Unreached{"a shape item's material index past the set's"};
            h->shape_ptrs[ix] = &s;
            g_cube_shape_si[&s] = SI;
        }
        M.shapes = h->shape_ptrs.data();
        pc::CubeGlobals g;
        g.default_shape_at = cls.def[2], g.gate_returns_one = cls.def[4], g.default_shape_key = e2g.default_pass_word;
        g_cube_active = true;
        const pr::CubeFacesResult r = pr::cull_cpu_shapes_cube_faces(M, views_result, g_cube->ctx, o.fr.view_tests, g);
        g_cube_active = false;
        g_cube_tally.run++, g_cube_tally.with_records += (r.result & 1) != 0;
        g_cube_models.push_back(std::move(h));
    } catch (const Missing& e) {
        g_cube_active = false;
        g_cube_tally.left["not handed over: " + e.what]++;
    } catch (const Unreached& e) {
        g_cube_active = false;
        g_cube_tally.left[std::string("not adapted: ") + e.hook]++;
    }
}

/// After the frame's culls: the cube key lists as queue records (ShapeListRecord: the same 0x18 layout), each record's
/// item E2's host item of its shape's guest SI (a shape no E2 run built: the record left out, counted)
void cube_queues_finish() {
    g_cube_queue_records.clear(), g_cube_queue_dropped.clear();
    if (!g_cube || !g_cube->M) return;
    std::map<uint64_t, const pr::ShapeListItem*> item_of;
    for (const auto& [it, r] : g_item_refs) item_of[r.guest_item] = it;
    for (int k = 0; k < 2; k++) {
        std::vector<pr::ShapeListRecord>& out = g_cube_queue_records[g_cube->list_guest[k]];
        size_t& dropped = g_cube_queue_dropped[g_cube->list_guest[k]];
        for (int32_t j = 0; j < g_cube->lists[k].count; j++) {
            const pc::CubeShadowRecord& c = *g_cube->lists[k].entries[j];
            const auto si = g_cube_shape_si.find(c.shape);
            const auto it = si != g_cube_shape_si.end() ? item_of.find(si->second) : item_of.end();
            if (it == item_of.end()) {
                dropped++;
                continue;
            }
            pr::ShapeListRecord& x = out.emplace_back();
            x.sort_key = c.key, x.mask = c.face_mask, x.sub_index = c.unk_0c, x.state = c.lod_material;
            x.item = it->second;
        }
    }
}

void b2_run(const GuestObjects& go, const SceneInputs& scene, uint64_t m, uint64_t views, uint32_t count, uint64_t ctx,
            uint32_t arena, uint32_t ix, CallObjects& o, const EngineOccluder* occ, const pc::ViewsGlobals& vg,
            const std::map<uint64_t, uint32_t>& inst_of, const std::vector<Instance>& instances, bool one_call, HostQuery& hq, Tally2& t,
            const std::map<uint64_t, ItemClass>& item_classes, const pr::ShapeListGlobals* e2g, Tally3& t3,
            const pr::BlocksGlobals* bg, Tally3& tg, const ModelClass& cls) {
    std::shared_ptr<ViewsObjects> v = std::make_shared<ViewsObjects>();
    g_views_current = v;   // (kept by an instance set model's drawer: its set points into it)
    g_instance_hosts.clear();
    v->vg = &vg;
    v->cg = g_instance_globals;
    v->ventries.resize(4096);   // (hr's arena: the instances' visible entries; the cursor checked against it below)
    v->arena.resize(64);
    v->cg.arena_cursor = v->ventries.data(), v->cg.arena.slots = v->arena.data(), v->cg.arena.core_tls_slot = 0;
    v->cg.hooks = vg.query.hooks;
    uint32_t result = 0;
    try {
        if (o.model.instance_set && !g_instance_globals_ok) throw Missing{"the instance cull's system words (the image record, tag 52; g_84cb56e0, g_84cb4fa8, [[[[g_84cb5a08]]+0xa0]]+0x64)"};
        if (o.model.instance_set && o.set.live_end > v->ventries.size()) throw Unreached{"an instance set over 4096 instances"};
        build_views(go, scene, m, views, count, ctx, ix, o, occ, *v);
        if ((ix & 3) && !hq.missing.empty()) throw Missing{hq.missing};
        v->hooks.ring = hq.ring.data(), v->hooks.ring_address = hq.ring_address, v->hooks.ring_count = (uint32_t)hq.ring.size();
        g_views = &v->hooks;
        result = pc::cull_model_views_call(ix, v->vm, v->views.data(), (int32_t)count, v->recs.data(), &v->k, o.fr.view_mask,
                                           o.fr.flags, (int32_t)arena, vg);
        g_views = nullptr;
    } catch (const Missing& e) {
        g_views = nullptr;
        t.left["not handed over: " + e.what]++;
        return;
    } catch (const Unreached& e) {
        g_views = nullptr;
        t.left[std::string("not adapted: ") + e.hook]++;
        return;
    }
    t.run++;
    {   // (b4: region E1 after the view loop, before E2 (0x8009f9f8))
        static const pr::ShapeListGlobals kNone{};
        e1_run(go, m, o, cls, result, item_classes, e2g ? *e2g : kNone);
    }
    for (const InstanceHost& h : v->ihosts) {   // (an instance set's instances: view 0's record, for hr's draw selection)
        if (h.records.empty()) continue;
        const pc::InstanceViewRecord& r = h.records[0];
        PortInstanceResult& x = g_port_instances[h.guest];
        x.visibility_mask = r.visibility_mask, x.lod = r.lod_source ? *r.lod_source : r.lod, x.view_depth = r.view_depth;
        const auto mi = inst_of.find(m);
        x.set_model = mi != inst_of.end() ? mi->second : 0xffffffffu;
    }
    if (const auto e2i = inst_of.find(m); e2i != inst_of.end() && one_call) {   // (b3: region E2 after the view loop)
        try {
            static const pr::ShapeListGlobals kNone{};
            e2_run(go, scene, m, views, o, *v, item_classes, e2g ? *e2g : kNone, e2i->second, t3);
        } catch (const Missing& e) {
            g_port_lists.erase(e2i->second), g_port_runs.erase(e2i->second);
            t3.left["not handed over: " + e.what]++;
        } catch (const Unreached& e) {
            g_port_lists.erase(e2i->second), g_port_runs.erase(e2i->second);
            t3.left[std::string("not adapted: ") + e.hook]++;
        }
    } else {
        t3.left[one_call ? "no hr instance for the unit" : "more than one call this present"]++;
    }
    // (region G after E2, reached when the view loop's result has bit 0 (cull_cpu_shapes_blocks))
    if (const auto gi = inst_of.find(m); gi != inst_of.end() && one_call && (result & 1)) {
        try {
            if (!bg) throw Missing{"region G's defaults and member table (record tag 58, its object [[[g_84cb5a08]]+0xa0])"};
            g_run(go, m, *bg, *v, (int32_t)count, gi->second);
            tg.run++;
        } catch (const Missing& e) {
            g_port_units.erase(gi->second);
            tg.left["not handed over: " + e.what]++;
        } catch (const Unreached& e) {
            g_port_units.erase(gi->second);
            tg.left[std::string("not adapted: ") + e.hook]++;
        }
    }
    if (!one_call) {
        t.left["(run) more than one call this present (the engine's record is the last call's)"]++;
        return;
    }
    t.one_call++;
    const auto io = inst_of.find(m);
    if (io == inst_of.end()) {
        t.left["(run) no hr instance for the unit"]++;
        return;
    }
    const Instance& inst = instances[io->second];
    const pc::ViewCullRecord* R = nullptr;
    for (const pc::ViewCullRecord& r : v->recs) {
        if (!r.view) break;
        if (r.view->view_index == 0) R = &r;
    }
    if (!o.model.instance_set && !inst.template_matrices) {   // (the port's results for hr's draw selection)
        PortCullResult& pr2 = g_port_results[io->second];
        pr2 = {};
        if (R) pr2.record = true, pr2.mask = R->mask, pr2.unk_14 = R->unk_14, pr2.lod = R->lod, pr2.flags = R->flags;
        const size_t stride = o.mset.viewCount;
        for (size_t i = 0; i < o.shape_ptrs.size(); i++) {   // (by h[SI+0x18], as the renderer's cascade_e5)
            const gsys::PassShape* sp = o.shape_ptrs[i];
            const size_t k = o.shape_index[i], e = sp ? (size_t)sp->material * stride : 0;
            if (!sp || !stride || e >= o.views.size() || k == 0xffff) continue;
            if (pr2.e5.size() <= k) pr2.e5.resize(k + 1);
            pr2.e5[k] = o.views[e].castBits;
        }
    }
    const bool engine_has = inst.view_record_given;
    (R != nullptr) == engine_has ? t.member_same++ : t.member_differ++;
    if (!R || !engine_has) {
        if ((R != nullptr) != engine_has && t.logged < 5) {
            t.logged++;
            std::fprintf(stderr, "hr: cull view loop port: membership differs for %s (instance %u): port %s, engine %s; result %#x\n",
                         inst.model->name.c_str(), io->second, R ? "a view 0 record" : "none", engine_has ? "a view 0 record" : "none", result);
        }
        return;
    }
    const uint64_t r10 = (uint64_t)R->mask | (uint64_t)R->unk_14 << 32;
    const uint32_t r18 = (uint32_t)R->unk_18 | (uint32_t)R->biased_lod << 8 | (uint32_t)R->lod << 16 | (uint32_t)R->flags << 24;
    uint32_t a[4] = {(uint32_t)r10, (uint32_t)(r10 >> 32), r18, 0}, e[4] = {(uint32_t)inst.vr_10, (uint32_t)(inst.vr_10 >> 32), inst.vr_18, 0};
    if (inst.cascade_mask_given) a[3] = R->mask | (uint32_t)R->flags << 24, e[3] = inst.cascade_r10 | (uint32_t)inst.cascade_r1b << 24;
    t.checked++;
    const bool same = std::equal(a, a + 4, e);
    t.equal += same;
    if (!same && t.logged < 5) {
        t.logged++;
        char item[200];
        std::snprintf(item, sizeof item, "cull view loop: view 0's record (+0x10, +0x14, +0x18..+0x1b, cascade record), unit %s (instance %u)",
                      inst.model->name.c_str(), io->second);
        port_check(item, go.present, a, sizeof a, e, sizeof e);
    }
}
}  // namespace

const std::map<uint32_t, PortCullResult>& cull_port_results() { return g_port_results; }
const std::map<uint32_t, std::vector<PortShapeRecord>>& cull_port_lists() { return g_port_lists; }
port::render::ShapeListRecord* cull_port_record(uint64_t r) {
    if (const auto k = g_kept_records.find(r); k != g_kept_records.end()) return k->second;
    auto c = g_cache_records.upper_bound(r);
    if (c == g_cache_records.begin()) return nullptr;
    --c;
    const uint64_t off = r - c->first;
    if (off % sizeof(pr::ShapeListRecord) || off / sizeof(pr::ShapeListRecord) >= c->second.capacity) return nullptr;
    return c->second.host + off / sizeof(pr::ShapeListRecord);
}
const std::map<uint64_t, PortInstanceResult>& cull_port_instances() { return g_port_instances; }
const std::map<uint32_t, std::map<uint16_t, PortRuns>>& cull_port_runs() { return g_port_runs; }
const std::map<uint32_t, PortUnitBlocks>& cull_port_unit_blocks() { return g_port_units; }
const std::map<uint32_t, std::vector<PortSetDraw>>& cull_port_set_draws() { return g_set_draws; }
bool cull_port_view0_word(uint16_t& out) {
    out = g_view0_word;
    return g_view0_word_set;
}

bool engine_occluder_parse(const std::vector<uint8_t>& ob, EngineOccluder& out) {
    if (ob.size() < 0x6e0) return false;
    port::cull::Occluder& eo = out.o;
    const uint8_t* b = ob.data();
    auto rd = [&](size_t o, auto& v) { std::memcpy(&v, b + o, sizeof v); };
    rd(0x0, eo.flags), rd(0x5c0, eo.depth_row_stride), rd(0x5c8, eo.depth_floor), rd(0x5d0, eo.grid_nx_minus_1), rd(0x5d2, eo.grid_ny_minus_1);
    int32_t rows = 0;   // (the cell rows: the current projection setup's ny, O+0x5c4; +0x5d2 is ny - 1)
    rd(0x5c4, rows);
    rd(0x5d4, eo.projection_scale), rd(0x5dc, eo.projection_offset), rd(0x6a0, eo.skip_depth), rd(0x6b0, eo.pyramid_cell_count),
        rd(0x6c0, eo.level_count);
    rd(0x6da, eo.top_level), rd(0x6de, eo.projection_mode);
    eo.projection = b + 0x5a0;
    const size_t nc = eo.depth_row_stride > 0 ? (size_t)eo.depth_row_stride * (size_t)std::max(rows, 0) : 0;
    if (ob.size() != 0x6e0 + nc * 8 + (size_t)eo.pyramid_cell_count * 12 + (size_t)eo.level_count * 6) return false;
    const uint8_t* w = b + 0x6e0;
    out.cells.resize(nc), out.pyramid.resize(eo.pyramid_cell_count), out.levels.resize(eo.level_count);
    for (size_t k = 0; k < nc; k++, w += 8) std::memcpy(&out.cells[k].far_depth, w, 4), out.cells[k].bits = w[7];
    for (size_t k = 0; k < eo.pyramid_cell_count; k++, w += 12)
        std::memcpy(&out.pyramid[k].far_depth, w, 4), std::memcpy(&out.pyramid[k].near_depth, w + 4, 4), out.pyramid[k].undecided = w[8];
    for (size_t k = 0; k < eo.level_count; k++, w += 6) std::memcpy(&out.levels[k].row_stride, w, 2), std::memcpy(&out.levels[k].first_cell, w + 4, 2);
    eo.depth_cells = out.cells.data(), eo.pyramid_cells = out.pyramid.data(), eo.levels = out.levels.data();
    return true;
}

void cull_shapes_port_prepare(const GuestObjects& go, const SceneInputs& scene,
                              const std::vector<SceneInputs::ModelSetupInputs>* units, const std::vector<Instance>& instances) {
    g_port_results.clear();
    g_port_lists.clear();
    g_list_objects.clear(), g_kept_records.clear(), g_cache_records.clear();
    g_item_refs.clear(), g_main_occluder = 0;
    g_port_instances.clear();
    g_port_runs.clear();
    g_port_units.clear();
    g_set_draws.clear(), g_set_drawers.clear(), g_views_current.reset();
    g_drawer_tally = {};
    drawer_table_read(go);
    g_view0_word_set = false;
    EngineOccluder occ_store;
    const EngineOccluder* occ = scene.engine_occluder() && engine_occluder_parse(*scene.engine_occluder(), occ_store) ? &occ_store : nullptr;
    // (the view loop's LOD globals: the scene's vfuncs as the image has them, the calling thread outside the loader's
    // range, as hr's own cull (renderer.cpp))
    pc::ViewsGlobals vg;
    vg.lod.scene_vfunc0 = 0x831f48b0u, vg.lod.scene_vfunc1 = 0x831f4d80u, vg.lod.loader_tls_low = 1, vg.lod.loader_tls_high = 0;
    HostQuery hq;
    hq.build(go, vg.query);
    instance_globals(go, vg.query.frame);
    std::map<uint64_t, int> calls_of;   // (kCcsCall records per model this present)
    for (const GuestObjects::Range* r : go.records(GuestTag::kCcsCall))
        if (r->bytes.size() >= 8) {
            uint64_t m;
            std::memcpy(&m, &r->bytes[0], 8);
            calls_of[m]++;
        }
    Tally2 t2;
    Tally3 t3, tg;
    pr::BlocksGlobals bg;
    const bool bg_ok = g_blocks_globals(go, vg.query.frame, bg);
    std::map<uint64_t, ItemClass> item_classes;
    pr::ShapeListGlobals e2g;
    const bool e2g_ok = e2_classes(go, item_classes, e2g);
    // (the hr instance of each unit)
    std::map<uint64_t, uint32_t> inst_of;
    if (units)
        for (const SceneInputs::ModelSetupInputs& s : *units)
            if (s.instance < instances.size() && instances[s.instance].model) inst_of[s.unit] = s.instance;
    std::map<uint64_t, ModelClass> classes;
    for (const GuestObjects::Range* r : go.records(GuestTag::kModelClass)) {
        if (r->bytes.size() < 19 * 8) continue;
        uint64_t w[19];
        std::memcpy(w, r->bytes.data(), sizeof w);
        ModelClass& c = classes[w[0]];
        std::memcpy(c.slot, w + 1, 56), std::memcpy(c.def, w + 8, 56), std::memcpy(c.sink, w + 15, 16);
        c.guard = (uint8_t)w[17], c.cast_type = w[18];
        if (r->bytes.size() >= 20 * 8) std::memcpy(&c.cube_cull, r->bytes.data() + 19 * 8, 8), c.has_cube_cull = true;
    }
    g_cube_models.clear(), g_cube_shape_si.clear(), g_cube_tally = {};
    g_cube.reset(), g_cube_why = "no cull call";
    for (const GuestObjects::Range* r : go.records(GuestTag::kCcsCall))
        if (r->bytes.size() >= 24) {
            uint64_t cx;
            std::memcpy(&cx, &r->bytes[16], 8);
            cube_set_build(go, cx);
            break;
        }
    Tally t;
    std::map<uint64_t, bool> seen;   // (the model's first call this present: the snapshot is as at its entry)
    for (const GuestObjects::Range* r : go.records(GuestTag::kCcsCall)) {
        if (r->bytes.size() < 40) continue;
        uint64_t m, views, ctx;
        uint32_t flags, count, arena;
        std::memcpy(&m, &r->bytes[0], 8), std::memcpy(&views, &r->bytes[8], 8), std::memcpy(&ctx, &r->bytes[16], 8);
        std::memcpy(&flags, &r->bytes[24], 4), std::memcpy(&count, &r->bytes[28], 4), std::memcpy(&arena, &r->bytes[32], 4);
        if (!m || seen[m]) continue;
        seen[m] = true;
        t.calls++;
        {
            uint64_t P = 0;
            uint8_t f = 0;
            if (go.read(m + 0x38, &P, 8) && P && go.read(P + 0x21, &f, 1) && (f & pr::ShapePassFlag::kRebuild)) t.rebuild_set++;
        }
        const auto cl = classes.find(m);
        if (cl == classes.end()) {
            t.left["no model class record (tag 49)"]++;
            continue;
        }
        auto o = std::make_unique<CallObjects>();
        pr::g_pass = {};
        bool rebuilt = false;
        uint32_t ix = 0;
        try {
            build(go, m, views, ctx, cl->second, *o);
            pr::g_pass.set = &o->mset, pr::g_pass.unit = &o->unit, pr::g_pass.bits = &o->bits;
            ix = pr::cull_cpu_shapes_prepare(o->model, flags, &o->view, count, o->ctx, arena, o->g, o->fr);
            t.index[ix << 8 | (count & 0xff) | (o->model.instance_set ? 0x10000u : 0u)]++;
            rebuilt = pr::g_pass.ran;
        } catch (const Missing& e) {
            t.left["not handed over: " + e.what]++;
            pr::g_pass = {};
            continue;
        } catch (const Unreached& e) {
            t.left[std::string("not adapted: ") + e.hook]++;
            pr::g_pass = {};
            continue;
        }
        pr::g_pass = {};
        t.run++, t.rebuilt += rebuilt;
        b2_run(go, scene, m, views, count, ctx, arena, ix, *o, occ, vg, inst_of, instances, calls_of[m] == 1, hq, t2, item_classes, e2g_ok ? &e2g : nullptr, t3, bg_ok ? &bg : nullptr, tg, cl->second);
        // (the check: per shape item, its material's view 0 entry against the cull's reads)
        const auto io = inst_of.find(m);
        if (io == inst_of.end()) {
            t.left["(run) no hr instance for the unit"]++;
            continue;
        }
        const Instance& inst = instances[io->second];
        const size_t vc = o->mset.viewCount, nm = o->mset.materialCount;
        std::vector<uint32_t> a, e;
        size_t n = 0, same = 0;
        for (size_t i = 0; i < o->shape_ptrs.size(); i++) {
            const gsys::PassShape* s = o->shape_ptrs[i];
            if (!s || vc == 0 || s->material >= nm) continue;
            const size_t k = o->shape_index[i];
            const gsys::MaterialViewEntry& v = o->views[(size_t)s->material * vc];
            const bool e5 = inst.cascade_e5_given && k < inst.cascade_e5.size();
            const bool e48 = inst.shape_loop_given && k < inst.shape_e4.size() && k < inst.shape_e8.size();
            if (!e5 && !e48) continue;
            const uint32_t pa[3] = {e48 ? v.drawFlags : 0u, e5 ? v.castBits : 0u, e48 ? v.passBits : 0u};
            const uint32_t pe[3] = {e48 ? inst.shape_e4[k] : 0u, e5 ? inst.cascade_e5[k] : 0u, e48 ? inst.shape_e8[k] : 0u};
            n++;
            same += std::equal(pa, pa + 3, pe);
            a.insert(a.end(), pa, pa + 3), e.insert(e.end(), pe, pe + 3);
        }
        if (!n) {
            t.left["(run) no e+4 / e+5 / e+8 handed over"]++;
            continue;
        }
        t.units++, t.shapes += n, t.shapes_equal += same, t.equal += same == n;
        t.units_rebuilt += rebuilt, t.equal_rebuilt += rebuilt && same == n;
        if (same != n && t.logged < 5) {
            t.logged++;
            char item[200];
            std::snprintf(item, sizeof item, "cull prepare: pass bits (e+4, e+5, e+8 per shape), unit %s (instance %u, %s)",
                          inst.model->name.c_str(), io->second, rebuilt ? "rebuilt" : "not rebuilt");
            port_check(item, go.present, a.data(), a.size() * 4, e.data(), e.size() * 4);
        }
    }
    std::fprintf(stderr,
                 "hr port check: cull prepare (view 0's e+4 / e+5 / e+8 per shape) at present %lld: %zu models (%zu with kRebuild at entry), %zu run (%zu rebuilt); "
                 "%zu units checked, %zu equal, %zu differ (rebuilt: %zu, %zu equal); shapes %zu equal of %zu\n",
                 go.present, t.calls, t.rebuild_set, t.run, t.rebuilt, t.units, t.equal, t.units - t.equal, t.units_rebuilt, t.equal_rebuilt,
                 t.shapes_equal, t.shapes);
    std::string w;
    for (const auto& [k, c] : t.index) w += std::to_string(c) + " x entry " + std::to_string(k >> 8 & 0xff) + " (" + std::to_string(k & 0xff) + " views" + (k >> 16 ? ", instance set" : "") + "); ";
    std::fprintf(stderr, "hr: cull prepare port: the view loop's entries: %s\n", w.c_str());
    w.clear();
    for (const auto& [k, c] : t.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: cull prepare port: left out: %s\n", w.c_str());
    std::fprintf(stderr,
                 "hr port check: cull view loop (view 0's record R+0x10..+0x1b; membership) at present %lld: %zu run, %zu with one call; "
                 "%zu records checked, %zu equal; membership %zu same, %zu differ\n",
                 go.present, t2.run, t2.one_call, t2.checked, t2.equal, t2.member_same, t2.member_differ);
    w.clear();
    for (const auto& [k, c] : t2.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: cull view loop port: left out: %s\n", w.c_str());
    std::fprintf(stderr, "hr: cull shape lists (region E2) on the port at present %lld: %zu models run, %zu list records\n", go.present, t3.run, t3.records);
    cube_queues_finish();
    {
        std::string q;
        for (const auto& [a, rs] : g_cube_queue_records) {
            char b[96];
            std::snprintf(b, sizeof b, " %#llx: %zu records (%zu left out: no E2 item)", (unsigned long long)a, rs.size(), g_cube_queue_dropped[a]);
            q += b;
        }
        std::fprintf(stderr, "hr: cull env cube faces (region E1) on the port at present %lld: %s; %zu models run, %zu with records; faces %d; queues%s\n",
                     go.present, g_cube ? (g_cube->M ? "face set built" : "no cube manager") : g_cube_why.c_str(), g_cube_tally.run,
                     g_cube_tally.with_records, g_cube && g_cube->M ? g_cube->set.face_count : 0, q.c_str());
        std::string lw;
        for (const auto& [k, c] : g_cube_tally.left) lw += std::to_string(c) + " " + k + "; ";
        if (!lw.empty()) std::fprintf(stderr, "hr: cull env cube faces port: left out: %s\n", lw.c_str());
    }
    w.clear();
    for (const auto& [k, c] : t3.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: cull shape lists port: left out: %s\n", w.c_str());
    std::fprintf(stderr, "hr: cull unit blocks (region G) on the port at present %lld: %zu models run, %zu with blocks written; "
                 "materials (ubo_material_copy_write): %zu built, %zu copies written, %zu not handed over\n", go.present, tg.run,
                 g_port_units.size(), g_material_stats.built, g_material_stats.written, g_material_stats.missing);
    w.clear();
    for (const auto& [k, c] : g_material_stats.why) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: cull unit blocks port: materials not handed over: %s\n", w.c_str());
    g_material_stats = {};
    w.clear();
    for (const auto& [k, c] : tg.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: cull unit blocks port: left out: %s\n", w.c_str());
    std::fprintf(stderr, "hr: instanced drawer (draw_occlusion_gated_b) on the port at present %lld: %zu set models, %zu calls, %zu instance draws "
                 "(%zu records by layer, %zu of another pass)\n",
                 go.present, g_drawer_tally.models, g_drawer_tally.calls, g_drawer_tally.drawn, g_drawer_tally.records, g_drawer_tally.other_pass);
    w.clear();
    for (const auto& [k, c] : g_drawer_tally.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: instanced drawer port: left out: %s\n", w.c_str());
}


bool cull_port_item(const pr::ShapeListItem* item, PortItemObjects& out) {
    const auto r = g_item_refs.find(item);
    if (r == g_item_refs.end()) return false;
    out.guest_item = r->second.guest_item, out.guest_model = r->second.guest_model;
    out.inst = r->second.inst, out.view_count = r->second.view_count;
    out.entries = r->second.lists->entries.data(), out.entry_count = (uint32_t)r->second.lists->entries.size();
    return true;
}

uint64_t cull_port_main_occluder() { return g_main_occluder; }

const std::vector<pr::ShapeListRecord>* cull_port_cube_queue(uint64_t guest_queue) {
    const auto it = g_cube_queue_records.find(guest_queue);
    return it == g_cube_queue_records.end() ? nullptr : &it->second;
}
bool cull_port_cube_active() { return g_cube_active; }

bool cull_port_set_draw(uint64_t guest_model, uint64_t guest_item, pr::InstanceDrawContext& ctx, uint32_t lod, uint32_t draw_flags,
                        const uint8_t* view, std::map<uint64_t, int>& drawn, std::string& why) {
    const auto it = g_set_drawers.find(guest_model);
    if (it == g_set_drawers.end()) return why = "the set model's drawer not built (set_draws_run left it out)", false;
    SetDrawer& sd = *it->second;
    DrawerRecorder& d = sd.d;
    if (g_drawer_table.empty()) return why = "the drawer table (record tag 61)", false;
    try {
        SetDrawer::ItemHost& ih = sd.item_of(guest_item);
        // (the pass view's camera: the job's view + 0x60)
        const uint8_t* cb = view + 0x60;
        std::memcpy(d.camera.side_planes, cb + 0x08, 0x40), std::memcpy(d.camera.view_columns, cb + 0x108, 0x40);
        std::memcpy(&d.camera.near_distance, cb + 0x1c8, 4), std::memcpy(&d.camera.far_distance, cb + 0x1cc, 4);
        d.camera_view = ctx.view_index;
        d.out = &drawn, d.have_current = false;
        d.lists = ih.lists.data(), d.list_count = (uint32_t)ih.lists.size();
        g_drawer = &d;
        pr::draw_occlusion_gated_b(ih.si, ctx, lod, draw_flags, g_drawer_table.data());
        g_drawer = nullptr;
        return true;
    } catch (const Missing& e) {
        g_drawer = nullptr;
        why = "not handed over: " + e.what;
    } catch (const Unreached& e) {
        g_drawer = nullptr;
        why = std::string("not adapted: ") + e.hook;
    }
    return false;
}
[[noreturn]] void cull_port_unreached(const char* hook) { throw Unreached{hook}; }

}  // namespace hr
