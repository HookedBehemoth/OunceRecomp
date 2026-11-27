// cull_cpu_shapes on its port: cull_shapes_port.h.
#include "cull_shapes_port.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>

#include "port/model/shape_pass_bits.h"
#include "port/render/cull_cpu_shapes.h"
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

namespace hr::port::model {
extern bool g_unreached;   // (model_setup_port.cpp: set by its hooks when one is called it does not provide)
}

// (cull_cpu_shapes_prepare's hooks: the pass bits' rebuild runs its port on the objects the adapter built (the current
// call's, g_pass); every other hook region A can reach is not provided: it throws Unreached)
namespace hr::port::render {

/// The current call's material set and unit for the pass bits' rebuild (set by the adapter around prepare)
struct PassBuild {
    model::PassMaterialSet* set = nullptr;
    model::PassUnit* unit = nullptr;
    const ShapePassBits* bits = nullptr;   // (the object the hook must be called with)
    bool ran = false;
};
PassBuild g_pass;

void model_shape_pass_bits_build(ShapePassBits* R, Model*) {
    if (!g_pass.set || R != g_pass.bits) throw hr::Unreached{"model_shape_pass_bits_build (no material set built)"};
    model::g_unreached = false;
    model::model_shape_pass_bits_build(*g_pass.set, *g_pass.unit);
    if (model::g_unreached) throw hr::Unreached{"the pass bits' unit vfuncs (+0x190 / +0x1e8 / +0x1f0)"};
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

namespace hr {

namespace pr = port::render;
namespace pm = port::model;
namespace block = port::block;

namespace {

/// The model class record (GuestTag::kModelClass) of one model
struct ModelClass {
    uint64_t slot[7] = {};   // vtable +0x0, +0x68, +0x190, +0x1e8, +0x1f0, +0x2a0, +0x2e8
    uint64_t def[7] = {};    // [g_84ca3148], [g_84ca3158], [g_84ca3100], [g_84ca3010], [g_84cb5d20], [g_84cd98e8], [g_84cd98e0]
    uint64_t sink[2] = {};   // the event sink's +0x0 (invoke), +0x10 (has listeners)
    uint8_t guard = 0;       // b[g_84ca3058]
    uint64_t cast_type = 0;  // [g_84ca3050]
};

/// The counts over the calls
struct Tally {
    size_t calls = 0, run = 0, rebuilt = 0, units = 0, equal = 0, shapes = 0, shapes_equal = 0, logged = 0;
    size_t units_rebuilt = 0, equal_rebuilt = 0;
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
    pm::PassMaterialSet mset;
    std::vector<pm::MaterialSetEntry> mats;
    std::vector<pm::MaterialViewEntry> views;
    pm::PassUnit unit;
    std::vector<pm::PassShape> shapes;
    std::vector<pm::PassShape*> shape_ptrs;
    std::vector<uint16_t> shape_index;   // (h[SI+0x18] per shape item)
    std::deque<pm::PassUnit> other_units;
    std::deque<pm::PassMaterialSet> other_sets;
    std::deque<std::vector<uint8_t>> other_caches;
    // (the view parameter chains)
    std::vector<pm::ViewParamMaterial> vmats;
    std::deque<pm::ViewParamShading> vshadings;
    std::deque<pm::ShadingParamCache> vcaches;
    std::deque<std::vector<block::ParamRecord>> vrecords;
    std::deque<block::ParamTable> vtables;
    std::deque<const block::ParamTable*> vtable_ptrs;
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
void build_view_param(const GuestObjects& go, uint64_t M, pm::ViewParamMaterial& vm, CallObjects& o) {
    const uint64_t sh = need<uint64_t>(go, M, "a material's shading [M] (the view parameter chain, tag 50)");
    const uint64_t pc = need<uint64_t>(go, sh + 0x88, "the shading's +0x88 (tag 50)");
    pm::ShadingParamCache& c = o.vcaches.emplace_back();
    c.view_param = need<int16_t>(go, pc + 0xc, "the shading's parameter cache +0xc (tag 50)");
    pm::ViewParamShading& s = o.vshadings.emplace_back();
    s.params = &c;
    vm.shading = &s;
    if (c.view_param == -1) return;
    const uint64_t tp = need<uint64_t>(go, sh + 0x10, "the shading's +0x10 (tag 50)");
    const uint64_t T = need<uint64_t>(go, tp, "the parameter table pointer (tag 50)");
    const uint64_t recs = need<uint64_t>(go, T + 0x20, "the parameter table's records (tag 50)");
    const uint64_t ra = recs + 0x18ll * c.view_param;
    std::vector<block::ParamRecord>& rv = o.vrecords.emplace_back((size_t)(uint16_t)c.view_param + 1);
    block::ParamRecord& r = rv[(size_t)(uint16_t)c.view_param];
    r.converter = need<uint64_t>(go, ra, "the view parameter's record (tag 50)");
    r.value_offset = need<uint16_t>(go, ra + 0x10, "the view parameter's record (tag 50)");
    r.type = need<uint8_t>(go, ra + 0x12, "the view parameter's record (tag 50)");
    if (c.view_param < 0) throw Missing{"a negative view parameter index"};
    block::ParamTable& t = o.vtables.emplace_back();
    t.records = rv.data();
    o.vtable_ptrs.push_back(&t);
    s.table = &o.vtable_ptrs.back();
    const uint64_t vals = need<uint64_t>(go, M + 0x48, "a material's value store [M+0x48] (tag 50)");
    std::vector<uint8_t>& v = o.vvalues.emplace_back((size_t)r.value_offset + 0x30, 0);
    if (!go.read(vals + r.value_offset, v.data() + r.value_offset, 0x30)) throw Missing{"the view parameter's value (tag 50)"};
    vm.values = v.data();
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
    pm::PassMaterialSet& S = o.mset;
    std::memcpy(&S.unk_18, &pb[0x18], 4), std::memcpy(&S.material_count, &pb[0x1c], 2);
    S.view_count = pb[0x20], S.flags = pb[0x21];
    std::memcpy(&S.summary, &pb[0x24], 4), std::memcpy(&S.pass_flags_any, &pb[0x2a], 2), std::memcpy(&S.cull_bits, &pb[0x2c], 4);
    S.cascade_mask_any = pb[0x30];
    S.view_caches = o.caches.data();
    const size_t nm = S.material_count, vc = S.view_count;
    o.mats.resize(nm), o.views.resize(nm * vc);
    for (size_t k = 0; k < nm; k++) {
        uint8_t e[0x14];
        if (!go.read(ma + 0x14 * k, e, sizeof e)) throw Missing{"the materials [P+8] (tag 19)"};
        pm::MaterialSetEntry& me = o.mats[k];
        std::memcpy(&me.state, e, 4), std::memcpy(&me.flags, e + 4, 4), std::memcpy(&me.pass_bits, e + 8, 4);
        std::memcpy(&me.pass_flags, e + 0xe, 2);
        me.state_class = e[0x10], me.cascade_mask = e[0x12];
    }
    for (size_t i = 0; i < o.views.size(); i++) {
        uint8_t e[0xc];
        if (!go.read(va + 0xc * i, e, sizeof e)) throw Missing{"the view entries [P+0x10] (tag 20)"};
        pm::MaterialViewEntry& ve = o.views[i];
        std::memcpy(&ve.flags, e, 4), ve.draw_flags = e[4], ve.cast_bits = e[5], std::memcpy(&ve.pass_bits, e + 8, 4);
    }
    S.materials = o.mats.data(), S.views = o.views.data();

    // (the unit as the pass bits read it: the vfuncs, the materials' view parameters, the shape items)
    pm::PassUnit& U = o.unit;
    U.view_param_fn = cls.slot[2], U.shape_count_fn = cls.slot[3], U.shape_get_fn = cls.slot[4];
    U.material_set = &S;
    if (U.shape_count_fn != pm::kUnitShapeCountDefault || U.shape_get_fn != pm::kUnitShapeGetDefault)
    {
        static thread_local char why[160];
        std::snprintf(why, sizeof why, "a unit shape count / getter vfunc not the default (+0x1e8 %#llx / +0x1f0 %#llx; default [g_84ca3100] %#llx)",
                      (unsigned long long)U.shape_count_fn, (unsigned long long)U.shape_get_fn, (unsigned long long)cls.def[2]);
        throw Unreached{why};
    }
    const bool rebuild = R.flags & pr::ShapePassFlag::kRebuild;
    const bool any_material = [&] {
        for (const pm::MaterialSetEntry& me : o.mats)
            if (me.flags & pm::MaterialFlag::kRebuild) return true;
        return false;
    }();
    if (rebuild && any_material && U.view_param_fn == pm::kUnitViewParamDefault) {
        const uint64_t mp = u64(0x110), mv = u64(0x108);
        o.vmats.resize(nm);
        for (size_t k = 0; k < nm; k++) {
            if (!(o.mats[k].flags & pm::MaterialFlag::kRebuild)) continue;
            const uint64_t Mk = mp ? need<uint64_t>(go, mp + 8 * k, "the material pointers [m+0x110] (tag 50)") : mv + 0x80 * k;
            build_view_param(go, Mk, o.vmats[k], o);
        }
        U.materials = o.vmats.data();   // (indexed as the engine's [m+0x108] array; the pointers' path reads the same entries)
    }
    U.shape_count = M.shape_count;
    const size_t ns = u16(0xf4);
    U.shape_count = (uint16_t)ns;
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
        pm::PassShape& s = o.shapes[i];
        uint64_t su;
        std::memcpy(&su, &sb[0x08], 8), std::memcpy(&s.record, &sb[0x18], 2), std::memcpy(&s.material, &sb[0x1a], 2);
        std::memcpy(&s.flags, &sb[0x22], 2);
        o.shape_index[i] = s.record;
        if (su == m) s.unit = &U;
        else if (su) {   // (another unit's: its view caches get the rebuild mark)
            pm::PassUnit& ou = o.other_units.emplace_back();
            const uint64_t OP = need<uint64_t>(go, su + 0x38, "a shape item's other unit (tag 2)");
            if (OP) {
                pm::PassMaterialSet& os = o.other_sets.emplace_back();
                os.view_count = need<uint8_t>(go, OP + 0x20, "the other unit's material set (tag 3)");
                std::vector<uint8_t>& oc = o.other_caches.emplace_back((size_t)os.view_count * pm::kViewCacheStride, 0);
                os.view_caches = oc.data();
                ou.material_set = &os;
            }
            s.unit = &ou;
        }
        o.shape_ptrs[i] = &s;
    }
    U.shapes = o.shape_ptrs.data();
}

}  // namespace

void cull_shapes_port_prepare(const GuestObjects& go, const std::vector<SceneInputs::ModelSetupInputs>* units,
                              const std::vector<Instance>& instances) {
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
        const auto cl = classes.find(m);
        if (cl == classes.end()) {
            t.left["no model class record (tag 49)"]++;
            continue;
        }
        auto o = std::make_unique<CallObjects>();
        pr::g_pass = {};
        bool rebuilt = false;
        try {
            build(go, m, views, ctx, cl->second, *o);
            pr::g_pass.set = &o->mset, pr::g_pass.unit = &o->unit, pr::g_pass.bits = &o->bits;
            const uint32_t ix = pr::cull_cpu_shapes_prepare(o->model, flags, &o->view, count, o->ctx, arena, o->g, o->fr);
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
        // (the check: per shape item, its material's view 0 entry against the cull's reads)
        const auto io = inst_of.find(m);
        if (io == inst_of.end()) {
            t.left["(run) no hr instance for the unit"]++;
            continue;
        }
        const Instance& inst = instances[io->second];
        const size_t vc = o->mset.view_count, nm = o->mset.material_count;
        std::vector<uint32_t> a, e;
        size_t n = 0, same = 0;
        for (size_t i = 0; i < o->shape_ptrs.size(); i++) {
            const pm::PassShape* s = o->shape_ptrs[i];
            if (!s || vc == 0 || s->material >= nm) continue;
            const size_t k = o->shape_index[i];
            const pm::MaterialViewEntry& v = o->views[(size_t)s->material * vc];
            const bool e5 = inst.cascade_e5_given && k < inst.cascade_e5.size();
            const bool e48 = inst.shape_loop_given && k < inst.shape_e4.size() && k < inst.shape_e8.size();
            if (!e5 && !e48) continue;
            const uint32_t pa[3] = {e48 ? v.draw_flags : 0u, e5 ? v.cast_bits : 0u, e48 ? v.pass_bits : 0u};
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
                 "hr port check: cull prepare (view 0's e+4 / e+5 / e+8 per shape) at present %lld: %zu models, %zu run (%zu rebuilt); "
                 "%zu units checked, %zu equal, %zu differ (rebuilt: %zu, %zu equal); shapes %zu equal of %zu\n",
                 go.present, t.calls, t.run, t.rebuilt, t.units, t.equal, t.units - t.equal, t.units_rebuilt, t.equal_rebuilt,
                 t.shapes_equal, t.shapes);
    std::string w;
    for (const auto& [k, c] : t.index) w += std::to_string(c) + " x entry " + std::to_string(k >> 8 & 0xff) + " (" + std::to_string(k & 0xff) + " views" + (k >> 16 ? ", instance set" : "") + "); ";
    std::fprintf(stderr, "hr: cull prepare port: the view loop's entries: %s\n", w.c_str());
    w.clear();
    for (const auto& [k, c] : t.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: cull prepare port: left out: %s\n", w.c_str());
}

}  // namespace hr
