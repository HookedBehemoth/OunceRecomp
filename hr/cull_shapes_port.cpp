// cull_cpu_shapes (0x8009bb80) run on libs/gsys (gsys_ShapeCull, gsys_ModelViews, gsys_InstanceDraw, gsys_JobRecord)
// from the handed-over guest objects (hr/guest_objects.h).
#include "cull_shapes_port.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>

#include "gsys/gsys_InstanceDraw.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/g3d/g3d_MaterialObj.h"
#include "nn/g3d/g3d_ResShaderParam.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/g3d/g3d_SkeletonObj.h"
#include "nn/util/util_Matrix.h"
#include "port_check.h"
#include "view_occluder.h"

// (the query block's report buffer: hr keeps no GPU object behind it)
void gsys::FinalizeQueryBuffer(gsys::QueryBlock&) {}
void gsys::InitializeQueryBuffer(gsys::QueryBlock&, uint64_t, const agl::detail::MemoryPool*, uint64_t, uint32_t) {}

namespace hr {

thread_local bool g_material_copy_active = false;

namespace {

/// Thrown when a call reaches an engine callback the adapter does not provide.
struct Unreached {
    const char* hook;
};

/// A missing input: the unit is left out with this reason.
struct Missing {
    std::string what;
};

template <typename T>
T need(const GuestObjects& go, uint64_t a, const char* what) {
    T v{};
    if (!go.read(a, &v, sizeof v)) throw Missing{what};
    return v;
}

/// The snapshot address of an image global (tag 52: {u64 hos_img_addr(base), u64 base}).
uint64_t image_address(const GuestObjects& go, uint64_t orig) {
    for (const GuestObjects::Range* r : go.records((GuestTag)52)) {
        if (r->bytes.size() < 16) continue;
        uint64_t host, base;
        std::memcpy(&host, r->bytes.data(), 8), std::memcpy(&base, r->bytes.data() + 8, 8);
        if (orig >= base) return host + (orig - base);
    }
    return 0;
}

/// The model class record (GuestTag::kModelClass) of one model.
struct ModelClass {
    uint64_t slot[7] = {};   // vtable +0x0, +0x68, +0x190, +0x1e8, +0x1f0, +0x2a0, +0x2e8
    uint64_t def[7] = {};    // [g_84ca3148], [g_84ca3158], [g_84ca3100], [g_84ca3010], [g_84cb5d20], [g_84cd98e8], [g_84cd98e0]
    uint64_t sink[2] = {};   // event sink +0x0 (invoke), +0x10 (has listeners)
    uint8_t guard = 0;       // b[g_84ca3058]
    uint64_t cast_type = 0;
    uint64_t cube_cull = 0;  // vtable +0x258
    bool has_cube_cull = false;
};

struct Tally {
    size_t calls = 0, run = 0, rebuilt = 0, units = 0, equal = 0, shapes = 0, shapes_equal = 0, logged = 0;
    size_t units_rebuilt = 0, equal_rebuilt = 0;
    size_t rebuild_set = 0;
    std::map<std::string, int> left;
    std::map<uint32_t, int> index;
};

struct MaterialCopyStats {
    size_t built = 0, written = 0, missing = 0;
    std::map<std::string, size_t> why;
};
MaterialCopyStats g_material_stats;

// ---- Region A: Prepare ------------------------------------------------------

struct PassBuild {
    gsys::PassMaterialSet* set = nullptr;
    gsys::PassUnit* unit = nullptr;
    const gsys::ShapePassBits* bits = nullptr;
    bool ran = false;
};

/// The guest model's vfuncs hr runs as libs' defaults (the image's default functions) and the others it does not have
struct PrepareModelSlots {
    uint64_t cast = 0, cast_default = 0;
    uint64_t shape_def_get = 0, shape_def_get_default = 0;
    uint64_t anim_step = 0, anim_step_default = 0;
    uint64_t spheres_update = 0, spheres_update_default = 0;
    uint8_t cast_type_guard = 0;   // the cast's type descriptor's static guard (unset: its initialization runs)
};

/// The model's event sink: the guest's vfuncs (only the defaults are hr's), its listener the guest's delegate
struct HostEventListener final : gsys::ShapeEventListener {
    uint64_t function = 0, default_function = 0;
    bool is_virtual = false;
    void Invoke(const gsys::ShapeEventRecord&) override {
        if (is_virtual) throw Unreached{"member_function_virtual_target"};
        throw Unreached{function == default_function ? "event_listener_default" : "member_function_call"};
    }
};
struct HostEventSink final : gsys::ShapeEventSink {
    uint64_t has_listeners = 0, has_listeners_default = 0, invoke = 0, invoke_default = 0;
    bool HasListeners() const override {
        if (has_listeners != has_listeners_default) throw Unreached{"event_sink_has_listeners"};
        return gsys::ShapeEventSink::HasListeners();
    }
    void Invoke(const gsys::ShapeEventRecord& r) override {
        if (invoke != invoke_default) throw Unreached{"event_sink_invoke"};
        gsys::ShapeEventSink::Invoke(r);
    }
};

struct HostPrepareModel final : gsys::ShapePrepareModel {
    PassBuild* pb = nullptr;
    PrepareModelSlots slots{};
    void BuildPassBits(gsys::ShapePassBits* R) override {
        if (!pb || !pb->set || R != pb->bits) throw Unreached{"model_shape_pass_bits_build (no material set built)"};
        gsys::BuildModelShapePassBits(*pb->set, *pb->unit);
        pb->ran = true;
    }
    void StepAnim(gsys::ShapeCullContext& ctx, uint32_t flags, uint32_t mask, const gsys::FirstView* views,
                  uint32_t count) override {
        if (slots.anim_step != slots.anim_step_default) throw Unreached{"model_anim_step_call (vfunc +0x2a0)"};
        gsys::ShapePrepareModel::StepAnim(ctx, flags, mask, views, count);
    }
    void UpdateShapeSpheres() override {
        if (slots.spheres_update != slots.spheres_update_default)
            throw Unreached{"model_shape_spheres_update_call (vfunc +0x2e8)"};
        gsys::ShapePrepareModel::UpdateShapeSpheres();
    }
    const gsys::ShapeDef* GetShapeDef(uint32_t entry) const override {
        if (slots.shape_def_get != slots.shape_def_get_default) throw Unreached{"model_shape_def_get_call"};
        return gsys::ShapePrepareModel::GetShapeDef(entry);
    }
    void GetInstanceSetScale(float*, float[3], uint32_t) override { throw Unreached{"model_instance_set_scale_call"}; }
    const gsys::ShapePrepareModel* AsPlacementModel() const override {
        if (!(slots.cast_type_guard & 1u)) throw Unreached{"cxa_guard_acquire"};
        if (slots.cast != slots.cast_default) throw Unreached{"model_cast_call"};
        return gsys::ShapePrepareModel::AsPlacementModel();
    }
};

struct HostSetInstance final : gsys::SetInstance {
    void SetWorldMatrixFull(const float*, float*, uint32_t, float) override { throw Unreached{"model_world_matrix_set_full"}; }
    void WriteMember0(gsys::InstanceBufferView&, uint32_t, uint64_t) override { throw Unreached{"instance_member0_write"}; }
    void WriteMember(gsys::InstanceBufferView&, uint32_t, uint64_t, uint32_t) override { throw Unreached{"instance_member_write"}; }
};

struct CallObjects {
    HostEventSink sink{};
    HostEventListener listener{};
    HostPrepareModel model{};
    gsys::ShapePassBits bits{};
    std::vector<uint8_t> caches;
    gsys::ModelViewFlags view_flags{};
    std::array<float, 4> sphere{};
    gsys::AnimController anim{};
    gsys::ShapePrepareInstanceSet set{};
    std::vector<HostSetInstance> insts;
    std::vector<gsys::SetInstance*> inst_ptrs;
    std::vector<std::array<float, 4>> inst_spheres;
    gsys::ShapeCullContext ctx{};
    gsys::FirstView view{};
    gsys::ShapePrepareGlobals g{};
    gsys::ShapePrepareFrame fr{};
    // Pass bits material set & unit
    gsys::PassMaterialSet mset{};
    std::vector<gsys::MaterialSetEntry> mats;
    std::vector<gsys::MaterialViewEntry> views;
    gsys::PassUnit unit{};
    std::vector<gsys::PassShape> shapes;
    std::vector<gsys::PassShape*> shape_ptrs;
    std::vector<uint16_t> shape_index;
    std::deque<gsys::PassUnit> other_units;
    std::deque<gsys::PassMaterialSet> other_sets;
    std::deque<std::vector<uint8_t>> other_caches;
    // View parameter chains
    std::vector<gsys::Material> vmats;
    std::deque<gsys::MaterialShading> vshadings;
    std::deque<gsys::ShadingParamCache> vcaches;
    std::deque<std::vector<gsys::MaterialParamRecord>> vrecords;
    std::deque<gsys::MaterialParamTable> vtables;
    std::deque<const gsys::MaterialParamTable*> vtable_ptrs;
    std::deque<std::vector<uint8_t>> vvalues;
};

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

void build(const GuestObjects& go, uint64_t m, uint64_t views, uint64_t ctx, const ModelClass& cls, CallObjects& o) {
    std::array<uint8_t, 0x300> mb{};
    if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
    auto u16 = [&](size_t off) { uint16_t v; std::memcpy(&v, &mb[off], 2); return v; };
    auto u32 = [&](size_t off) { uint32_t v; std::memcpy(&v, &mb[off], 4); return v; };
    auto u64 = [&](size_t off) { uint64_t v; std::memcpy(&v, &mb[off], 8); return v; };

    PrepareModelSlots& slots = o.model.slots;
    slots.cast = cls.slot[0], slots.shape_def_get = cls.slot[4], slots.anim_step = cls.slot[5], slots.spheres_update = cls.slot[6];
    slots.anim_step_default = cls.def[0], slots.spheres_update_default = cls.def[1], slots.shape_def_get_default = cls.def[2];
    slots.cast_default = cls.def[3], slots.cast_type_guard = cls.guard;
    o.sink.invoke = cls.sink[0], o.sink.has_listeners = cls.sink[1];
    o.sink.has_listeners_default = cls.def[4], o.sink.invoke_default = cls.def[5];

    gsys::ShapePrepareModel& M = o.model;
    M.viewMask = u32(0x8), M.cullFlags = u16(0x10), M.state = u16(0x12), M.cycle = u16(0x14), M.frameFlags = mb[0x16];
    M.shapeCount = u16(0x24);
    M.pEventSink = &o.sink;
    // the sink's listener: the guest's delegate (object +0x98, member function +0xa0, adjustment +0xa8; bit 0 virtual)
    if (u64(0x98) != 0 && ((u64(0xa8) & 1u) | u64(0xa0)) != 0) {
        o.listener.function = u64(0xa0), o.listener.default_function = cls.def[6];
        o.listener.is_virtual = (u64(0xa8) & 1u) != 0;
        o.sink.pListener = &o.listener;
    }
    std::memcpy(M.sphereStorage, &mb[0x68], 16);
    std::memcpy(M.offset, &mb[0x2d0], 12);
    M.placementFlags = u16(0x2fc);

    const uint64_t sp = u64(0x60);
    if (sp == m + 0x68) M.pSphere = M.sphereStorage;
    else if (sp) {
        if (!go.read(sp, o.sphere.data(), 16)) throw Missing{"the model sphere [m+0x60] (tag 9)"};
        M.pSphere = o.sphere.data();
    }
    if (u64(0x50)) M.pViewFlags = &o.view_flags;
    if (const uint64_t a = u64(0x168)) {
        o.anim.pOwner = nullptr;
        o.anim.list0Count = need<int32_t>(go, a + 0x10, "the animation controller [m+0x168] (tag 50)");
        o.anim.list1Count = need<int32_t>(go, a + 0x20, "the animation controller (tag 50)");
        o.anim.list2Count = need<int32_t>(go, a + 0x30, "the animation controller (tag 50)");
        o.anim.rate = need<float>(go, a + 0x40, "the animation controller (tag 50)");
        o.anim.flags = need<uint8_t>(go, a + 0x44, "the animation controller (tag 50)");
        const uint8_t f = o.anim.flags;
        const bool steps = ((f >> gsys::AnimFlag::kEnabledBit) & 1) &&
                           ((!((f >> gsys::AnimFlag::kSkipList0Bit) & 1) && o.anim.list0Count >= 1) ||
                            (!((f >> gsys::AnimFlag::kSkipList1Bit) & 1) && o.anim.list1Count >= 1) ||
                            (!((f >> gsys::AnimFlag::kSkipList2Bit) & 1) && o.anim.list2Count >= 1));
        if (steps && slots.anim_step == slots.anim_step_default) throw Unreached{"the animation item lists (anim_list_step's items)"};
        M.pAnim = &o.anim;
    }
    if (((M.state >> gsys::ShapeModelState::kSpheresDirtyBit) & 1) && M.pSphere == M.sphereStorage &&
        slots.spheres_update == slots.spheres_update_default)
        throw Unreached{"the shape spheres' update (update_shape_spheres' shape worlds)"};

    if (const uint64_t X = u64(0x48)) {
        gsys::ShapePrepareInstanceSet& S = o.set;
        if (!go.read(X, &S, sizeof(S))) throw Missing{"the instance set [m+0x48] (tag 5)"};
        const uint64_t xm = reinterpret_cast<uint64_t>(S.pModel);
        const uint64_t arr = reinterpret_cast<uint64_t>(S.ppInstances);
        S.ppInstances = nullptr;
        if (xm != m) throw Missing{"an instance set of another model"};
        S.pModel = &M;
        if (!((S.flags >> gsys::ShapeInstanceSetFlag::kDoneBit) & 1)) {
            const uint32_t n = S.instanceCount;
            o.insts.resize(n), o.inst_ptrs.resize(n), o.inst_spheres.resize(n);
            for (uint32_t i = 0; i < n; i++) {
                const uint64_t I = need<uint64_t>(go, arr + 8ull * i, "the instance pointers (tag 6)");
                std::array<uint8_t, 0xa0> ib{};
                if (!go.read(I, ib.data(), ib.size())) throw Missing{"an instance (tag 7)"};
                gsys::SetInstance& si = o.insts[i];
                std::memcpy(&si.dirtyMask, &ib[0x78], 8), std::memcpy(&si.bufferIndex, &ib[0x84], 2);
                std::memcpy(&si.flags, &ib[0x86], 2), std::memcpy(&si.slotState, &ib[0x88], 2);
                uint64_t ws;
                std::memcpy(&ws, &ib[0x28], 8);
                if (!go.read(ws, o.inst_spheres[i].data(), 16)) throw Missing{"an instance's world sphere [I+0x28]"};
                si.pWorldSphere = o.inst_spheres[i].data();
                const bool live = (si.flags >> gsys::SetInstanceFlag::kLiveBit) & 1;
                const bool rebuild = ((si.flags >> gsys::SetInstanceFlag::kWorldDirtyBit) & 1) || (S.flags & gsys::ShapeInstanceSetFlag::kRebuildAll);
                if (live && !rebuild && (si.flags & gsys::SetInstanceFlag::kSlotCopy))
                    throw Unreached{"an instance's slot copy (the instance buffers and member layout)"};
                o.inst_ptrs[i] = &si;
            }
            S.ppInstances = o.inst_ptrs.data();
        }
        M.pInstanceSet = &S;
    }

    o.ctx.viewMask = need<uint32_t>(go, ctx + 0x3b2c, "the context +0x3b2c (tag 17)");
    o.ctx.timeStep = need<float>(go, ctx + 0x3b40, "the context +0x3b40 (tag 17)");
    o.view.flags = need<uint8_t>(go, views + 2, "the first view (tag 15)");

    const uint64_t P = u64(0x38);
    std::array<uint8_t, 0x40> pb{};
    if (!P || !go.read(P, pb.data(), pb.size())) throw Missing{"the pass bits [m+0x38] (tag 3)"};
    uint64_t ca, ma, va;
    std::memcpy(&ca, &pb[0x00], 8), std::memcpy(&ma, &pb[0x08], 8), std::memcpy(&va, &pb[0x10], 8);
    gsys::ShapePassBits& R = o.bits;
    std::memcpy(&R.queuesUsed, &pb[0x18], 4);
    R.viewCacheCount = pb[0x20], R.flags = pb[0x21];
    std::memcpy(&R.viewFlags, &pb[0x2c], 4);
    o.caches.assign((size_t)R.viewCacheCount * gsys::kShapeViewCacheSize, 0);
    if (!o.caches.empty() && !go.read(ca, o.caches.data(), o.caches.size())) throw Missing{"the view caches [P] (tag 14)"};
    R.pViewCaches = o.caches.data();
    M.pPassBits = &R;

    gsys::PassMaterialSet& S = o.mset;
    std::memcpy(&S, pb.data(), sizeof(S));
    S.pViewCaches = o.caches.data();
    const size_t nm = S.materialCount, vc = S.viewCount;
    o.mats.resize(nm), o.views.resize(nm * vc);
    if (nm && !go.read(ma, o.mats.data(), nm * sizeof(gsys::MaterialSetEntry))) throw Missing{"the materials [P+8] (tag 19)"};
    if (!o.views.empty() && !go.read(va, o.views.data(), o.views.size() * sizeof(gsys::MaterialViewEntry)))
        throw Missing{"the view entries [P+0x10] (tag 20)"};
    S.pMaterials = o.mats.data(), S.pViews = o.views.data();

    constexpr uint64_t kUnitViewParamDefault = 0x80d12740ull;
    constexpr uint64_t kUnitShapeCountDefault = 0x80517330ull;
    constexpr uint64_t kUnitShapeGetDefault = 0x80517340ull;
    gsys::PassUnit& U = o.unit;
    U.pMaterialSet = &S;
    if (cls.slot[3] != kUnitShapeCountDefault || cls.slot[4] != kUnitShapeGetDefault) {
        static thread_local char why[160];
        std::snprintf(why, sizeof why, "a unit shape count / getter vfunc not the default (+0x1e8 %#llx / +0x1f0 %#llx; default [g_84ca3100] %#llx)",
                      (unsigned long long)cls.slot[3], (unsigned long long)cls.slot[4], (unsigned long long)cls.def[2]);
        throw Unreached{why};
    }
    const bool rebuild = R.flags & gsys::ShapePassFlag::kRebuild;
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
        U.pMaterials = o.vmats.data();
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
        else if (su) {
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

// ---- View loop & Instances --------------------------------------------------

struct DrawerRecorder;

// (the instance buffer's alignment vfunc [vt+0x28]: the engine's default (0x100) and field (+0x88) functions)
uint64_t g_default_alignment_fn = 0, g_field_alignment_fn = 0;

/// An instance's uniform block [I+0x10] (one per guest object, shared by the set's instances): the guest's size,
/// element count, copy nibble, pool offset and storage alignment; its elements' CPU mapping hr's (the LOD words the
/// flush writes, not read back); the binds record the object (the draws' LOD per object) and bind as a uniform block.
struct HostUniformObject final : agl::ShaderStorageBlock {
    DrawerRecorder* rec = nullptr;
    uint64_t handle = 0;
    uint64_t alignment_fn = 0;
    std::vector<uint8_t> map;
    uint32_t GetAlignment() const override {
        if (alignment_fn == g_default_alignment_fn) return 0x100;
        if (alignment_fn == g_field_alignment_fn) return GetStorageAlignment();
        throw Unreached{"agl::UniformBlock::GetAlignment (a virtual alignment)"};
    }
    void BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, int32_t slot, uint64_t address,
                   usize size) const override;
};


struct InstanceHost {
    uint64_t guest = 0;
    uint64_t guest_ubo = 0;
    uint64_t guest_cond = 0;
    gsys::ModelInstance inst{};
    std::vector<gsys::InstanceViewRecord> records;
    std::deque<uint8_t> forced;
    std::array<float, 4> sphere{};
    gsys::NearViewBits near{};
    bool has_near = false;
    gsys::LodInstanceResource res{};
    gsys::ResourceSlot slot{};
    gsys::ResourceOwner owner{};
    uint8_t loaded = 0;
    gsys::ResourceHandle handle{};
    std::deque<gsys::ResourceLoadState> states;
    std::vector<gsys::ResourceDependency> deps;
    gsys::ModelUnit unit{};
    gsys::ModelUnitParams up{};
    gsys::ModelInfo Q{};
};

struct HostQueryObject final : gsys::ModelQueryObject {
    uint32_t Gate() const override { return 0; }
    void AdjustModel(gsys::ModelQuery&) const override { throw Unreached{"query_object_adjust (the model's query object)"}; }
    void AdjustInstance(gsys::InstanceQuery&) const override {}
};

struct HostCascadeSet final : gsys::ModelCascadeSet {
    uint64_t GetVtableSlot(uint64_t) const override { throw Unreached{"cascade_vtable_slot (a virtual cascade test)"}; }
    uint32_t CallCascadeTest(uint64_t, const float*, uint32_t, uint32_t) const override {
        throw Unreached{"call_cascade_test (a non-default cascade test)"};
    }
};

struct ViewsObjects;

struct HostViewsModel final : gsys::ViewsModel {
    ViewsObjects* vo = nullptr;
    int32_t GetQueryCount() const override;
    gsys::QueryObject* GetQueryObject(int32_t j) const override;
    uint32_t CallInstancesView(uint32_t entry, gsys::ModelViewRecord& r, int32_t count, const gsys::CullCalc*,
                               uint32_t flags16, int32_t arena) const override;
};

/// The model's LOD owner ([model+0x88]): the scene's rule when both LOD functions are the scene's
struct HostLodOwner final : gsys::SceneLodSettings {
    static constexpr uint64_t kSceneLod0 = 0x831f48b0, kSceneLod1 = 0x831f4d80;
    uint64_t lod0 = kSceneLod0, lod1 = kSceneLod1;   // the guest's vtable slots
    /// STOPGAP(owner-lod-function): another owner's own LOD function is not run; it answers the minimum LOD (as the
    /// port's hook did)
    s32 SelectLod(gsys::InstanceViewRecord& rec, const gsys::LodQuery& query, const gsys::LodGlobals& globals) const override {
        if (lod1 != kSceneLod1 || lod0 != kSceneLod0) return query.minLod;
        return SceneLodSettings::SelectLod(rec, query, globals);
    }
};

struct HostInstanceCullModel final : gsys::ModelInstanceCullModel {
    ViewsObjects* vo = nullptr;
    int32_t GetQueryCount() const override;
    gsys::QueryObject* GetQueryObject(int32_t j) const override;
};

struct ViewsObjects {
    std::deque<gsys::ViewCamera> cams;
    std::map<uint64_t, const gsys::ViewCamera*> cam_of;
    std::vector<gsys::ModelView> views;
    gsys::ModelViewCullParams params{};
    std::vector<gsys::ModelLodBlock> blocks;
    std::deque<uint8_t> forced_lods;
    gsys::NearViewBits near{};
    std::array<float, 4> sphere{};
    gsys::ViewsInstanceSet X{};
    HostLodOwner S{};
    gsys::LodSceneParams sp{};
    agl::utl::ParameterNode node{};
    gsys::ModelInfo Q{};
    gsys::ModelUnitParams up{};
    gsys::ModelUnit unit{};
    HostQueryObject qobj{};
    HostViewsModel vm{};
    std::vector<gsys::QueryObject> items;
    std::vector<gsys::ReadbackRecord> rb;
    std::deque<gsys::ReadbackQueue> rq;
    std::deque<std::vector<gsys::ReadbackEntry>> rq_entries;
    HostCascadeSet cset{};
    std::vector<gsys::ShadowCascadePlanes> cplanes;
    std::array<float, 32> skip{};
    gsys::CullCalc k{};
    std::vector<gsys::ModelViewRecord> recs;
    // Query ring & instance hosts
    gsys::QueryBlock* ring = nullptr;
    uint64_t ring_address = 0;
    uint32_t ring_count = 0;
    std::deque<InstanceHost> ihosts;
    std::map<uint64_t, HostUniformObject> ubo_objects;
    std::map<uint64_t, gsys::InstanceConditionalBlock> cond_blocks;
    std::map<const gsys::ModelInstance*, InstanceHost*> ihost_of;
    std::vector<gsys::ModelInstance*> iptrs;
    gsys::ModelInstanceSet iset{};
    std::vector<gsys::ModelVisibleList> vlists;
    std::vector<gsys::ModelLodBlock> itables;
    HostInstanceCullModel icm{};
    gsys::ReadbackSet rset{};
    std::vector<gsys::ModelVisibleEntry> ventries;
    std::vector<gsys::CullArenaSlot> arena;
    gsys::ArenaGlobals arena_globals{};
    agl::detail::MemoryPool host_pool{};
    gsys::ModelInstanceCullGlobals cg{};
    const gsys::ViewsGlobals* vg = nullptr;
};

int32_t HostViewsModel::GetQueryCount() const { return vo ? (int32_t)vo->items.size() : 0; }
gsys::QueryObject* HostViewsModel::GetQueryObject(int32_t j) const {
    if (!vo || j < 0 || (size_t)j >= vo->items.size()) std::abort();
    return &vo->items[(size_t)j];
}
uint32_t HostViewsModel::CallInstancesView(uint32_t entry, gsys::ModelViewRecord& r, int32_t count,
                                           const gsys::CullCalc*, uint32_t flags16, int32_t arena) const {
    if (!vo || !vo->vg) std::abort();
    gsys::ModelInstanceCullArgs a{};
    a.pModel = &vo->icm, a.pSelf = &vo->vm, a.pRecord = &r, a.count = count;
    a.pReadback = &vo->rset, a.pCascades = &vo->k.cascades, a.flags = flags16, a.arena = arena;
    return gsys::CallModelInstancesView(entry, a, vo->vg->lod, vo->cg, vo->vg->query);
}
int32_t HostInstanceCullModel::GetQueryCount() const { return vo ? (int32_t)vo->items.size() : 0; }
gsys::QueryObject* HostInstanceCullModel::GetQueryObject(int32_t j) const {
    if (!vo || j < 0 || (size_t)j >= vo->items.size()) std::abort();
    return &vo->items[(size_t)j];
}

const gsys::ViewCamera* camera(const GuestObjects& go, uint64_t C, ViewsObjects& o) {
    if (!C) return nullptr;
    if (const auto it = o.cam_of.find(C); it != o.cam_of.end()) return it->second;
    gsys::ViewCamera& c = o.cams.emplace_back();
    if (!go.read(C, &c, sizeof(c))) {
        o.cams.pop_back();
        throw Missing{"a view camera [V+0x18+8k] (tag 16)"};
    }
    o.cam_of[C] = &c;
    return &c;
}

std::map<uint32_t, PortCullResult> g_port_results;
std::map<uint64_t, PortInstanceResult> g_port_instances;
std::map<uint32_t, std::vector<PortShapeRecord>> g_port_lists;
std::map<uint32_t, std::map<uint16_t, PortRuns>> g_port_runs;
uint16_t g_view0_word = 0;
bool g_view0_word_set = false;

struct Tally3 {
    size_t run = 0, records = 0;
    std::map<std::string, int> left;
};

// ---- Region E2: Shape lists -------------------------------------------------

/// A shape item class's vfuncs (record tag 53: +0x30 the part count, +0x38 the part box, +0x40 the sphere, +0x48 the
/// LOD test, +0x60 the pass word), guest code addresses
struct ItemClass {
    uint64_t partCount = 0, partBox = 0, sphere = 0, lodTest = 0, passWord = 0;
};

/// The engine's default bodies of those vfuncs (record tag 54) and the cascade sphere test's: an item whose vfunc is
/// the default runs libs' gsys::ShapeListItem body
struct ItemDefaults {
    uint64_t partCount = 0, sphere = 0, passWord = 0, lodTest = 0, sphereTest = 0;
    /// shape_item_pass_word, the base class's pass word (w[[item+0x68] + 0x40k + 0x38], the default's body too)
    static constexpr uint64_t kBasePassWord = 0x800a8780u;
};

bool e2_classes(const GuestObjects& go, std::map<uint64_t, ItemClass>& classes, ItemDefaults& g) {
    classes.clear();
    for (const GuestObjects::Range* r : go.records(GuestTag::kItemClass)) {
        if (r->bytes.size() < 48) continue;
        uint64_t w[6];
        std::memcpy(w, r->bytes.data(), 48);
        ItemClass& c = classes[w[0]];
        c.partCount = w[1], c.partBox = w[2], c.sphere = w[3], c.lodTest = w[4], c.passWord = w[5];
    }
    for (const GuestObjects::Range* r : go.records(GuestTag::kShapeDefaults)) {
        if (r->bytes.size() < 48) continue;
        uint64_t w[6];
        std::memcpy(w, r->bytes.data(), 48);
        g.partCount = w[1], g.sphere = w[2], g.passWord = w[3], g.lodTest = w[4], g.sphereTest = w[5];
        return true;
    }
    return false;
}

struct HostShapeListModel final : gsys::ShapeListModel {
};

/// A shape item: its class's vfuncs that are the engine's defaults run libs' bodies, the others are not ported
struct HostShapeListItem final : gsys::ShapeListItem {
    ItemClass fns{};
    const ItemDefaults* defaults = nullptr;

    int32_t GetPartCount(int32_t lod) const override {
        if (fns.partCount != defaults->partCount) throw Unreached{"item_part_count"};
        return gsys::ShapeListItem::GetPartCount(lod);
    }
    void GetPartBox(uint32_t, int32_t, float[6]) const override { throw Unreached{"item_part_box"}; }
    void GetSphere(float sph[4]) const override {
        if (fns.sphere != defaults->sphere) throw Unreached{"item_sphere_get"};
        gsys::ShapeListItem::GetSphere(sph);
    }
    uint32_t TestLod(gsys::ShapeViewLocals& locals) const override {
        if (fns.lodTest != defaults->lodTest) throw Unreached{"item_lod_test"};
        return gsys::ShapeListItem::TestLod(locals);
    }
    uint32_t GetPassWord(int32_t k) const override {
        if (fns.passWord != defaults->passWord && fns.passWord != ItemDefaults::kBasePassWord) throw Unreached{"item_pass_word_call"};
        return gsys::ShapeListItem::GetPassWord(k);
    }
};

struct HostShapeListContext final : gsys::ShapeListContext {
    void AllocGeometrySlot(const void*, uint32_t, int32_t, uint32_t, uint32_t) const override {
        throw Unreached{"cull_geometry_slot_alloc"};
    }
};

struct ListObjects {
    HostShapeListModel model{};
    std::vector<uint16_t> indices;
    gsys::ShapeListParams params{};
    std::vector<gsys::ShapeViewCache> caches;
    std::deque<std::vector<gsys::ShapeListRecord>> rec_store;
    std::deque<std::vector<gsys::ShapeListRecord*>> queue_store;
    std::vector<gsys::ShapeListMaterial> mats;
    std::vector<gsys::MaterialViewVariant> variants;
    gsys::ItemMaterials item_mats{};
    gsys::ShapeListItemModel item_model{};
    std::array<float, 4> model_sphere{};
    std::vector<gsys::ShapeCullEntry> entries;
    std::deque<std::array<float, 5>> entry_spheres;
    std::map<uint64_t, gsys::ShapeFshpDesc> fshps;
    std::deque<std::vector<gsys::LodMesh>> meshes;
    std::deque<std::vector<gsys::MeshSubmesh>> submeshes;
    std::deque<std::vector<sead::CullBox>> boxes;
    std::deque<std::vector<gsys::SubmeshRun>> run_lists;
    std::map<uint16_t, std::vector<gsys::ItemSubmeshRuns*>> runs_of;
    std::deque<sead::CameraVolume> volumes;
    std::deque<gsys::ItemSlots> slots;
    std::deque<std::vector<gsys::ItemSubmeshRuns>> runs;
    std::deque<HostShapeListItem> items;
    std::vector<gsys::ShapeListItem*> item_ptrs;
    std::map<uint64_t, uint16_t> item_index;
    std::map<uint64_t, gsys::ShapeListItem*> item_at;
    std::deque<gsys::ShapeListCamera> cams;
    std::deque<gsys::ShapeListView> views;
    std::deque<std::vector<gsys::ShapeListRecord*>> list_store;
    std::vector<gsys::ShapeViewRecord> vrs;
    gsys::ShapeListInstanceSet iset{};
    std::deque<gsys::ShapeListInstance> insts;
    std::vector<const gsys::ShapeListInstance*> inst_ptrs;
    gsys::PushList push{};
    std::vector<const void*> push_entries;
    std::vector<gsys::ShadowCascadePlanes> cplanes;
    HostCascadeSet F{};
    uint8_t shadow_unk2b0 = 0;
    std::array<float, 16> skip_limits{};
    HostShapeListContext ctx{};
    std::vector<gsys::ShapeListModelView> model_views;
};

std::vector<std::unique_ptr<ListObjects>> g_list_objects;
struct ItemRef {
    uint64_t guest_item = 0, guest_model = 0;
    uint32_t inst = 0, view_count = 0;
    const ListObjects* lists = nullptr;
};
std::map<const gsys::ShapeListItem*, ItemRef> g_item_refs;
uint64_t g_main_occluder = 0;
std::map<uint64_t, gsys::ShapeListRecord*> g_kept_records;
struct CacheRecords {
    gsys::ShapeListRecord* host = nullptr;
    size_t capacity = 0;
};
std::map<uint64_t, CacheRecords> g_cache_records;

const gsys::ShapeFshpDesc* e2_fshp(const GuestObjects& go, uint64_t A, ListObjects& L) {
    if (!A) return nullptr;
    if (const auto it = L.fshps.find(A); it != L.fshps.end()) return &it->second;
    gsys::ShapeFshpDesc& f = L.fshps[A];
    f.lodCount = need<uint8_t>(go, A + 0x5b, "an fshp +0x5b ([[SI+0x68]+8] / [entry+0])");
    const uint64_t M = need<uint64_t>(go, A + 0x18, "an fshp +0x18");
    std::vector<gsys::LodMesh>& ms = L.meshes.emplace_back(f.lodCount);
    for (uint32_t l = 0; l < f.lodCount; l++) {
        ms[l].submeshCount = need<uint16_t>(go, M + 0x38ull * l + 0x34, "an fshp's LOD meshes [F+0x18] 0x38 each");
        const uint64_t SM = need<uint64_t>(go, M + 0x38ull * l, "an fshp's LOD meshes [F+0x18] 0x38 each");
        std::vector<gsys::MeshSubmesh>& sv = L.submeshes.emplace_back(ms[l].submeshCount);
        if (SM && go.read(SM, sv.data(), 8ull * sv.size())) ms[l].pSubmeshes = sv.data();
    }
    f.pLodMeshes = ms.data();
    return &f;
}

void set_draws_run(const GuestObjects& go, const SceneInputs& scene, uint64_t m, const std::array<uint8_t, 0x300>& mb,
                   ListObjects& L, ViewsObjects& v, uint32_t inst);

void e2_run(const GuestObjects& go, const SceneInputs& scene, uint64_t m, uint64_t views, const CallObjects& o,
            ViewsObjects& v, const std::map<uint64_t, ItemClass>& classes, const ItemDefaults& g,
            uint32_t inst, Tally3& t) {
    auto L = std::make_unique<ListObjects>();
    std::array<uint8_t, 0x300> mb{};
    if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
    auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
    gsys::ShapeListModel& M = L->model;
    std::memcpy(&M.shapeCount, &mb[0x24], 2);
    const uint64_t IX = u64(0x30);
    L->indices.resize(M.shapeCount);
    for (uint32_t k = 0; k < M.shapeCount; k++) L->indices[k] = need<uint16_t>(go, IX + 2ull * k, "the shape indices [m+0x30] (h[m+0x24] u16)");
    M.pShapeIndices = L->indices.data();

    const uint64_t P = u64(0x38);
    std::array<uint8_t, 0x40> pb{};
    if (!go.read(P, pb.data(), pb.size())) throw Missing{"the pass bits [m+0x38] (tag 3)"};
    gsys::ShapeListParams& D = L->params;
    uint64_t ca, ma;
    std::memcpy(&ca, &pb[0], 8), std::memcpy(&ma, &pb[8], 8);
    D.variantCount = pb[0x20], D.camera = pb[0x22], D.queuesUsed = o.bits.queuesUsed;
    const uint32_t nm = (uint32_t)o.mats.size();
    L->mats.resize(nm);
    for (uint32_t k = 0; k < nm; k++) {
        if (!go.read(ma + 0x14ull * k, &L->mats[k], sizeof(L->mats[k]))) throw Missing{"a material [P+8] (tag 19)"};
    }
    if (o.mset.viewCount != D.variantCount) throw Unreached{"the set's view count differs from b[P+0x20]"};
    L->variants.resize(o.views.size());
    for (size_t i = 0; i < o.views.size(); i++) {
        L->variants[i].flags = o.views[i].drawFlags;
        L->variants[i].shadowMask = o.views[i].castBits;
        L->variants[i].cameraMask = o.views[i].passBits;
    }
    D.pMaterials = L->mats.data(), D.pVariants = L->variants.data();
    M.pParams = &D;

    const uint64_t SIs = u64(0x158);
    L->item_mats.pMaterials = L->mats.data();
    L->item_model.pParams = &L->item_mats;
    const uint64_t SP = u64(0x60);
    L->item_model.sphereInline = (SP == m + 0x68);
    if (!L->item_model.sphereInline) {
        if (!go.read(SP, L->model_sphere.data(), 16)) throw Missing{"the model sphere [m+0x60] (tag 9)"};
        L->item_model.pSphere = L->model_sphere.data();
    }
    L->model_views.assign(64, gsys::ShapeListModelView{});
    if (const uint64_t MV = u64(0x40))
        for (uint32_t w = 0; w < 64; w++) go.read(MV + 0x100ull * w + 0x60, &L->model_views[w].unk60, 4, GuestTag::kQueueObj);
    L->item_model.pViews = L->model_views.data();

    const uint64_t EN = u64(0x100);
    uint32_t nvi = 0;
    for (const gsys::ModelViewRecord& r : v.recs) {
        if (!r.pView) break;
        nvi = std::max<uint32_t>(nvi, r.pView->viewIndex + 1u);
    }
    uint16_t max_idx = 0;
    for (uint16_t ix : L->indices) max_idx = std::max(max_idx, ix);
    L->item_ptrs.assign(M.shapeCount ? max_idx + 1u : 0u, nullptr);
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
        if (c == classes.end()) no_class = true;
        HostShapeListItem& it = L->items.emplace_back();
        it.fns = c == classes.end() ? kNoClass : c->second, it.defaults = &g;
        it.pModel = &L->item_model;
        std::memcpy(&it.entryIndex, &b[0x18], 2), std::memcpy(&it.materialIndex, &b[0x1a], 2), std::memcpy(&it.flags, &b[0x1e], 2);
        it.keyLow = b[0x20], std::memcpy(&it.keyHigh, &b[0x22], 2), std::memcpy(&it.drawFlags, &b[0x54], 4);
        std::memcpy(&it.unk10, &b[0x10], 4), std::memcpy(&it.unk28, &b[0x28], 4);
        if (it.materialIndex >= nm) throw Unreached{"a shape item's material index past the set's"};
        const uint64_t SL = b64(0x68);
        gsys::ItemSlots& sl = L->slots.emplace_back();
        if (SL) {
            std::array<uint8_t, 0x280> sb{};
            if (!go.read(SL, sb.data(), sb.size())) throw Missing{"a shape item's slots [SI+0x68] (tag 21)"};
            uint64_t fa;
            std::memcpy(&fa, &sb[8], 8);
            sl.pFshp = e2_fshp(go, fa, *L);
            for (int k = 0; k < 10; k++) std::memcpy(&sl.passWords[k], &sb[0x38 + 0x40 * k], 4);
        }
        it.pSlots = &sl;
        size_t runs_cap = 4097;
        if (sl.pFshp) {
            runs_cap = 1;
            for (uint32_t l = 0; l < sl.pFshp->lodCount; l++) runs_cap = std::max<size_t>(runs_cap, sl.pFshp->pLodMeshes[l].submeshCount + 1u);
        }
        if (const uint64_t RU = b64(0x78)) {
            std::vector<gsys::ItemSubmeshRuns>& rs = L->runs.emplace_back(nvi);
            for (uint32_t w = 0; w < nvi; w++) {
                rs[w].lod = need<uint8_t>(go, RU + 0x18ull * w + 0x10, "a shape item's submesh runs [SI+0x78] (tag 22)");
                rs[w].flags = need<uint8_t>(go, RU + 0x18ull * w + 0x11, "a shape item's submesh runs [SI+0x78] (tag 22)");
                if ((rs[w].flags & 1) && (it.drawFlags & gsys::ShapeItemFlag::kSubmeshRuns) == gsys::ShapeItemFlag::kSubmeshRuns) {
                    if (need<uint64_t>(go, RU + 0x18ull * w, "a shape item's submesh runs [SI+0x78] (tag 22)"))
                        rs[w].pRuns = L->run_lists.emplace_back(runs_cap).data();
                    else
                        throw Unreached{"a shape item's run list with no list [L+0] (the direct draw)"};
                    L->runs_of[it.entryIndex].resize(nvi, nullptr);
                    L->runs_of[it.entryIndex][w] = &rs[w];
                }
            }
            it.pSubmeshRuns = rs.data();
        }
        it.pSlotObject = reinterpret_cast<const void*>(b64(0x80));
        if (it.drawFlags & gsys::ShapeItemFlag::kSlotAlloc) throw Unreached{"cull_geometry_slot_alloc (a shape item's geometry slot)"};
        L->item_ptrs[ix] = &it;
        L->item_index[SI] = ix;
        L->item_at[SI] = &it;
    }

    uint32_t ne = 0;
    for (const gsys::ShapeListItem& it : L->items) ne = std::max<uint32_t>(ne, it.entryIndex + 1u);
    L->entries.resize(ne);
    for (const gsys::ShapeListItem& it : L->items) {
        gsys::ShapeCullEntry& e = L->entries[it.entryIndex];
        if (e.pWorldSphere) continue;
        const uint64_t EA = EN + 0x70ull * it.entryIndex;
        if (!go.read(EA, &e, sizeof(e))) throw Missing{"a shape entry [m+0x100] (tag 13)"};
        const gsys::ShapeFshpDesc* f = e2_fshp(go, reinterpret_cast<uint64_t>(e.pFshp), *L);
        e.pFshp = f;
        const uint64_t WS = reinterpret_cast<uint64_t>(e.pWorldSphere);
        std::array<float, 5>& ws = L->entry_spheres.emplace_back();
        if (!WS || !go.read(WS, ws.data(), 20)) throw Missing{"a shape entry's world sphere [E+0x38] (0x14 bytes)"};
        e.pWorldSphere = ws.data();
        const uint64_t WB = reinterpret_cast<uint64_t>(e.pWorldBoxes);
        e.pWorldBoxes = nullptr;
        if (L->runs_of.count(it.entryIndex)) {
            size_t nb = 0;
            for (uint32_t l = 0; f && l < f->lodCount; l++) {
                if (!f->pLodMeshes[l].pSubmeshes) throw Missing{"an fshp's LOD mesh submeshes [mesh+0] 8 x count (tag 56)"};
                nb += f->pLodMeshes[l].submeshCount;
            }
            std::vector<sead::CullBox>& bx = L->boxes.emplace_back(nb);
            if (!f || !WB || !go.read(WB, bx.data(), 0x20ull * nb)) throw Missing{"a shape entry's world boxes [E+0x40] 0x20 per LOD submesh (tag 56)"};
            e.pWorldBoxes = bx.data();
        }
    }
    L->item_model.pShapeEntries = L->entries.data();
    M.ppShapes = L->item_ptrs.data();

    L->caches.resize(std::max<uint32_t>(D.variantCount, nvi));
    const size_t cap = 3ull * M.shapeCount + 4;
    for (const gsys::ModelViewRecord& r : v.recs) {
        if (!r.pView) break;
        const uint32_t vi = r.pView->viewIndex;
        const uint64_t C = ca + 0x78ull * vi;
        gsys::ShapeViewCache& R = L->caches[vi];
        if (!ca || !go.read(C, &R, sizeof(R))) throw Missing{"a view cache [[m+0x38]] + 0x78 view (tag 14)"};
        const uint64_t rbase = reinterpret_cast<uint64_t>(R.pRecords);
        R.pRecords = L->rec_store.emplace_back(cap).data();
        if (rbase) g_cache_records[rbase] = {R.pRecords, cap};
        for (int q = 0; q < gsys::ShapeQueue::kCount; q++) {
            const uint64_t qa = reinterpret_cast<uint64_t>(R.queues[q].ppRecords);
            const uint16_t qn = R.queues[q].count;
            std::vector<gsys::ShapeListRecord*>& qs = L->queue_store.emplace_back(cap + qn);
            R.queues[q].ppRecords = qs.data();
            std::vector<gsys::ShapeListRecord>& kept = L->rec_store.emplace_back(qn);
            for (uint32_t j = 0; j < qn; j++) {
                const uint64_t RA = need<uint64_t>(go, qa + 8ull * j, "a view cache queue's records [C+8+0x10k] (8 x count)");
                gsys::ShapeListRecord& x = kept[j];
                if (!go.read(RA, &x, sizeof(x))) throw Missing{"a view cache queue's record (0x18 bytes at each pointer)"};
                const uint64_t ia = reinterpret_cast<uint64_t>(x.pItem);
                const auto f = L->item_at.find(ia);
                if (f == L->item_at.end()) throw Missing{"a kept record's shape item not among the model's"};
                x.pItem = f->second;
                qs[j] = &x;
                g_kept_records[RA] = &x;
            }
        }
    }
    D.pViewCaches = L->caches.data();

    const ViewOccluder* main_occ = scene.engine_occluder();
    std::map<const gsys::ModelView*, gsys::ShapeListView*> view_of;
    for (const gsys::ModelViewRecord& r : v.recs) {
        if (!r.pView) break;
        if (view_of.count(r.pView)) continue;
        gsys::ShapeListView& V = L->views.emplace_back();
        V.viewIndex = r.pView->viewIndex, V.viewBits = r.pView->unk03;
        const gsys::ViewCamera* C = r.pView->ppCameras[D.camera];
        if (!C) throw Missing{"the view's camera record [V+0x18+8k] (tag 16)"};
        V.ppCameras[D.camera] = C;
        if (!L->runs_of.empty()) {
            const size_t vi = (size_t)(r.pView - v.views.data());
            const uint64_t VA = views + 0x830ull * vi;
            const uint64_t O = need<uint64_t>(go, VA + 0x818, "a view (tag 15)");
            if (O) {
                if (V.viewIndex != 0 || !main_occ) throw Missing{"the view's occluder [V+0x818] (SceneInputs::engine_occluder, view 0's)"};
                V.pOccluder = &main_occ->occ;
            }
        }
        for (int q = 0; q < gsys::ShapeQueue::kCount; q++) V.lists[q].ppEntries = L->list_store.emplace_back(4 * cap + 64).data();
        view_of[r.pView] = &V;
    }
    for (const gsys::ModelViewRecord& r : v.recs) {
        if (!r.pView) break;
        gsys::ShapeViewRecord& x = L->vrs.emplace_back();
        x.pView = view_of[r.pView], x.cameraMask = r.mask, x.recordMask = r.unk14;
        x.bytes = (uint32_t)r.unk18 | ((uint32_t)r.biasedLod << 8) | ((uint32_t)r.lod << 16) | ((uint32_t)r.flags << 24);
        x.lodDistance = r.fade;
    }
    L->vrs.emplace_back();

    if (const uint64_t PO = u64(0x50)) M.pPushObject = reinterpret_cast<const void*>(PO), M.pushCount = need<uint16_t>(go, PO + 0x12, "the push object [m+0x50] +0x12 (tag 8)");
    if (o.model.pInstanceSet) {
        for (const InstanceHost& h : v.ihosts) {
            gsys::ShapeListInstance& x = L->insts.emplace_back();
            x.flags = h.inst.flags, x.pPushObject = reinterpret_cast<const void*>(h.guest_cond);
            if ((x.flags & gsys::ShapeListInstance::kPush) && h.guest_cond)
                x.pushCount = need<uint16_t>(go, h.guest_cond + 0x12, "an instance's push object [I+0x90] +0x12");
            L->inst_ptrs.push_back(&x);
        }
        L->iset.ppInstances = L->inst_ptrs.data(), L->iset.count = (uint16_t)L->inst_ptrs.size();
        M.pInstanceSet = &L->iset;
    }
    L->push_entries.resize(4096);
    L->push.capacity = 4096, L->push.ppEntries = L->push_entries.data();
    L->ctx.pPushList = &L->push;

    if (const SceneInputs::SunShadowRecord* sr = scene.sun_shadow_record()) {
        L->cplanes.resize(sr->records.size());
        for (size_t c = 0; c < sr->records.size(); c++) {
            L->cplanes[c].planeCount = sr->records[c].plane_count;
            std::memcpy(L->cplanes[c].planes, sr->records[c].planes, sizeof L->cplanes[c].planes);
        }
        for (int c = 0; c < 16; c++) L->skip_limits[c] = sr->skip_limit[c];
        L->ctx.shadows.pSkipLimits = L->skip_limits.data();
        gsys::ModelCascadeSet& F = L->F;
        F.boxFn = sr->box_fn, F.boxAdjust = sr->box_adj;
        F.sphereFn = sr->sphere_fn, F.sphereAdjust = sr->sphere_adj;
        F.cascadeCount = sr->cascade_count;
        F.planesCount = (uint32_t)std::min<size_t>(sr->planes_count, L->cplanes.size());
        F.pCascadePlanes = L->cplanes.data();
        L->shadow_unk2b0 = sr->unk_2b0;
        L->ctx.shadows.setCount = 1, L->ctx.shadows.pSets = &F;
        L->ctx.shadows.defaultSphereFn = g.sphereTest;
        L->ctx.shadows.defaultBoxFn = sr->box_resolved;
        L->ctx.pShadowUnk2b0 = &L->shadow_unk2b0;
        for (const gsys::ModelViewRecord& r : v.recs)
            if (r.pView && r.pView->viewIndex != 0 && sr->shadow_count > 1) throw Missing{"the sun shadow of a view other than 0"};
    } else {
        for (const gsys::ModelViewRecord& r : v.recs)
            if (r.pView && (r.flags & 0x10)) throw Missing{"the sun shadow record (SceneInputs::sun_shadow_record)"};
    }

    if (no_class) throw Missing{"a shape item's class slots (record tag 53)"};
    if (!g.passWord) throw Missing{"the shape lists' defaults (record tag 54)"};

    gsys::CullCpuShapesShapeLists(M, L->vrs.data(), L->ctx, 0);

    std::vector<PortShapeRecord>& out = g_port_lists[inst];
    out.clear();
    std::map<const gsys::ShapeListItem*, uint64_t> si_of;
    for (const auto& [SI, it] : L->item_at) si_of[it] = SI;
    for (const gsys::ShapeListView& V : L->views)
        for (int q = 0; q < gsys::ShapeQueue::kCount; q++)
            for (int32_t j = 0; j < V.lists[q].count; j++) {
                const gsys::ShapeListRecord& x = *V.lists[q].ppEntries[j];
                const auto sx = si_of.find(x.pItem);
                out.push_back({V.viewIndex, (uint8_t)q, x.pItem ? x.pItem->entryIndex : (uint16_t)0xffff, x.mask, x.state, x.sortKey,
                               sx != si_of.end() ? sx->second : 0});
                t.records++;
            }
    std::map<uint16_t, PortRuns>& ro = g_port_runs[inst];
    ro.clear();
    for (const auto& [e, per_view] : L->runs_of) {
        if (per_view.empty() || !per_view[0]) continue;
        const gsys::ItemSubmeshRuns& lr = *per_view[0];
        PortRuns& x = ro[e];
        x.lod = lr.lod;
        for (const gsys::SubmeshRun* s = lr.pRuns; s && s->count != 0; s++) x.runs.push_back({s->first, s->count, s->lod});
    }
    t.run++;
    if (u64(0x48)) set_draws_run(go, scene, m, mb, *L, v, inst);
    for (const auto& [SI, it] : L->item_at) g_item_refs[it] = {SI, m, inst, nvi, L.get()};
    g_list_objects.push_back(std::move(L));
}

// ---- Instanced drawer (gsys::DrawOcclusionGated) ----------------------------

/// The guest's drawer table entry (record tag 61): a pointer to member {function address, this adjust << 1 | virtual}
struct GuestDrawerEntry {
    uint64_t function = 0;
    int64_t adjust = 0;
    static constexpr int64_t kVirtual = 1;
};
static_assert(sizeof(GuestDrawerEntry) == 0x10);

// The image's visible-list drawers (libs' ModelInstanceSet members)
constexpr uint64_t kDrawVisibleListLoop = 0x80861440ull;
constexpr uint64_t kDrawVisibleListQueried = 0x807cfa00ull;
constexpr uint64_t kDrawVisibleListGated = 0x808ef6b0ull;

const uint8_t kLodTag[16] = {};

struct DrawerRecorder {
    const gsys::InstanceDrawSet* set = nullptr;
    std::map<std::pair<uint64_t, uint32_t>, uint64_t> instance_of;
    uint64_t object = 0;
    gsys::ProgramLocations locations{};
    gsys::BoundProgram program{};
    gsys::PassViewCamera camera{};
    uint32_t camera_view = 0;
    const gsys::JobLodDrawList* lists = nullptr;
    uint32_t list_count = 0;
    std::vector<uint8_t> block_flags = std::vector<uint8_t>(0x10000);
    bool have_current = false;
    uint64_t current = 0;
    std::map<uint64_t, int>* out = nullptr;
    void draw(int lod) {
        if (!have_current) throw Unreached{"an instanced draw before any instance's uniform object"};
        (*out)[current] = lod;
    }
};

void HostUniformObject::BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, int32_t slot, uint64_t address,
                                  usize size) const {
    if (!rec) throw Unreached{"ubo_object_bind (an object of no instance of the set)"};
    rec->object = handle;
    agl::UniformBlock::BindStage(pCmd, stage, slot, address, size);
}

struct InstCmdBackend final : nn::gfx::CommandBufferBackend {
    DrawerRecorder* rec = nullptr;
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const float[4]) override {}
    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, uint32_t, uint32_t) override {}
    void SetStencilMask(void*, uint32_t, uint32_t) override {}
    void SetStencilRef(void*, uint32_t, uint32_t) override {}
    void SetDepthBounds(void*, bool, float, float) override {}
    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, float, float, float) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, uint32_t) override {}
    void SetDepthClamp(void*, bool) override {}
    void SetRasterizerDiscard(void*, bool) override {}
    void SetConservativeRasterEnable(void*, bool) override {}
    void BindProgram(void*, const void*, uint32_t) override {}
    void BindVertexAttribState(void*, int32_t, const void*) override {}
    void BindVertexStreamState(void*, int32_t, const void*) override {}
    void BindVertexBuffer(void*, int32_t, uint64_t, size_t) override {}
    void BindUniformBuffer(void*, uint32_t, int32_t, uint64_t address, size_t) override {
        const auto it = rec->instance_of.find({rec->object, (uint32_t)(address >> 8)});
        if (it == rec->instance_of.end()) throw Unreached{"command_bind_uniform_buffer (an element of no instance of the set)"};
        rec->current = it->second, rec->have_current = true;
    }
    void BindStorageBuffer(void*, uint32_t, int32_t, uint64_t, size_t) override {}
    uint64_t GetTextureHandle(void*, uint32_t, uint32_t) override { return 0; }
    void BindTexture(void*, uint32_t, int32_t, uint64_t) override {}
    void DrawElementsInstanced(void*, uint32_t, uint32_t, uint64_t indexBufferAddress, int32_t, int32_t, int32_t,
                               int32_t) override {
        const auto* p = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(indexBufferAddress));
        if (p < kLodTag || p >= kLodTag + sizeof kLodTag) throw Unreached{"a LOD mesh draw of another index buffer"};
        rec->draw((int)(p - kLodTag));
    }
    void CallCommands(void*, const uint64_t* pList) override {
        const auto* p = reinterpret_cast<const uint8_t*>(pList) - offsetof(gsys::JobLodDrawList, commandList);
        const auto* base = reinterpret_cast<const uint8_t*>(rec->lists);
        if (!rec->lists || p < base || p >= base + sizeof(gsys::JobLodDrawList) * rec->list_count ||
            (p - base) % sizeof(gsys::JobLodDrawList))
            throw Unreached{"command_call_list (another list than the item's LOD lists)"};
        rec->draw((int)((p - base) / sizeof(gsys::JobLodDrawList)));
    }
    void DrawMeshTasks(void*, uint32_t, uint32_t) override { rec->draw(-1); }
};

struct HostInstanceDrawSet final : gsys::InstanceDrawSet {
    DrawerRecorder* rec = nullptr;
    /// The table's other drawers: libs' loop for the first table index holding the guest's function
    template <uint32_t I>
    void DrawEntry(gsys::JobDrawContext& ctx, const gsys::JobShapeItem& item, uint32_t lod, uint32_t mask) const {
        gsys::CallInstanceDrawer(I, *this, ctx, item, (int32_t)lod, mask);
    }
    void DrawVirtual(gsys::JobDrawContext&, const gsys::JobShapeItem&, uint32_t, uint32_t) const {
        throw Unreached{"instance_set_virtual_drawer"};
    }
    void DrawAdjusted(gsys::JobDrawContext&, const gsys::JobShapeItem&, uint32_t, uint32_t) const {
        throw Unreached{"instance_set_drawer_call with an adjust"};
    }
    int32_t DrawElsewhere(uint32_t, gsys::JobDrawContext*, const gsys::JobShapeItem*, int32_t, uint32_t) const override {
        throw Unreached{"instance_drawer_elsewhere (a visible-list loop through the table)"};
    }
};

struct HostInstOcclusionQuery final : gsys::JobOcclusionQuery {
    DrawerRecorder* rec = nullptr;
    uint32_t BeginInstanceGate(agl::JobHolder*, uint8_t, uint32_t) const override { return 1; }
    void DrawIndirect(agl::JobHolder*, uint8_t, uint32_t) const override { rec->draw(-1); }
    void SetPrimitiveRestart(agl::JobHolder*, uint32_t) const override {}
};

struct HostInstShapeItem final : gsys::JobShapeItem {
    DrawerRecorder* rec = nullptr;
    uint32_t BindMaterial(gsys::JobDrawContext* ctx) const override {
        ctx->pBoundProgram = &rec->program;
        return 1;
    }
};

struct HostInstRenderPass final : gsys::JobRenderPass {
    DrawerRecorder* rec = nullptr;
    const gsys::PassViewCamera* GetPassViewCamera(uint32_t view_index) const override {
        if (view_index != rec->camera_view) throw Unreached{"pass_view_camera (a view other than the job's)"};
        return &rec->camera;
    }
};

struct HostInstDrawModel final : gsys::JobDrawModel {
    uint32_t GetBlocksPerView() const override { return blocksPerView; }
};

std::map<uint32_t, std::vector<PortSetDraw>> g_set_draws;
std::vector<gsys::InstanceDrawer> g_drawer_table;

template <uint32_t... I>
constexpr std::array<gsys::InstanceDrawer, sizeof...(I)> host_drawers(std::integer_sequence<uint32_t, I...>) {
    return {static_cast<gsys::InstanceDrawer>(&HostInstanceDrawSet::DrawEntry<I>)...};
}
const std::array<gsys::InstanceDrawer, gsys::kDrawerTableEntries> kHostDrawers =
    host_drawers(std::make_integer_sequence<uint32_t, gsys::kDrawerTableEntries>{});
struct DrawerTally {
    size_t models = 0, records = 0, other_pass = 0, calls = 0, drawn = 0;
    std::map<std::string, size_t> left;
} g_drawer_tally;

void drawer_table_read(const GuestObjects& go) {
    g_drawer_table.clear();
    for (const GuestObjects::Range* r : go.records(GuestTag::kDrawerTable)) {
        if (r->bytes.size() < 16ull * gsys::kDrawerTableEntries) continue;
        std::vector<GuestDrawerEntry> guest(gsys::kDrawerTableEntries);
        std::memcpy(guest.data(), r->bytes.data(), 16ull * gsys::kDrawerTableEntries);
        std::map<uint64_t, uint32_t> index_of_function;
        for (uint32_t i = 0; i < gsys::kDrawerTableEntries; i++)
            if (!(guest[i].adjust & GuestDrawerEntry::kVirtual)) index_of_function.emplace(guest[i].function, i);
        g_drawer_table.resize(gsys::kDrawerTableEntries);
        for (uint32_t i = 0; i < gsys::kDrawerTableEntries; i++) {
            const GuestDrawerEntry& e = guest[i];
            gsys::InstanceDrawer& d = g_drawer_table[i];
            if (e.adjust & GuestDrawerEntry::kVirtual) d = static_cast<gsys::InstanceDrawer>(&HostInstanceDrawSet::DrawVirtual);
            else if (e.function == kDrawVisibleListGated) d = &gsys::ModelInstanceSet::DrawVisibleListGated;
            else if (e.function == kDrawVisibleListQueried) d = &gsys::ModelInstanceSet::DrawVisibleListQueried;
            else if (e.function == kDrawVisibleListLoop) d = &gsys::ModelInstanceSet::DrawVisibleListLoop;
            else if ((e.adjust >> 1) != 0) d = static_cast<gsys::InstanceDrawer>(&HostInstanceDrawSet::DrawAdjusted);
            else d = kHostDrawers[index_of_function.at(e.function)];
        }
        break;
    }
}

struct JobObjects {
    gsys::RenderPassKey K;
    gsys::JobPass P{};
    std::vector<gsys::JobPassView> views;
    std::vector<gsys::JobPassTableEntry> table;
    std::vector<uint64_t> table_items;
    std::array<gsys::ArenaSlot, 3> slots{};
    gsys::JobContext jc{};
    HostInstRenderPass rp{};
    InstCmdBackend cmd_backend{};
    nn::gfx::CommandBuffer cmd{};
    agl::JobHolder holder{};
    gsys::JobDrawContext ctx{};
    uint32_t vi = 0, draw_flags = 0;
    const uint8_t* view_bytes = nullptr;
};

bool job_objects(const PassCull& pcl, JobObjects& j) {
    if (pcl.job_inputs.size() != PassCull::kJobInputsSize) return false;
    const uint8_t* b = pcl.job_inputs.data();
    static_assert(sizeof(gsys::JobPass) == 0x5d0 && sizeof(gsys::JobPassView) == 0x480);
    // the key's words (+0x00..+0x4f, +0x78..+0xaf; its delegate the empty one, its name null), the pass
    std::memcpy(static_cast<void*>(&j.K), b, offsetof(gsys::RenderPassKey, perShapeDraw));
    std::memcpy(static_cast<void*>(j.K.scissor), b + offsetof(gsys::RenderPassKey, scissor), 0xb0 - offsetof(gsys::RenderPassKey, scissor));
    std::memcpy(&j.P, b + 0xb0, 0x5d0);
    const uint8_t* vb = b + 0x680;
    const uint8_t* eb = b + 0xb00;
    std::memcpy(&j.vi, b + 0xb20, 4), std::memcpy(&j.draw_flags, b + 0xb24, 4);
    j.view_bytes = vb;
    j.views.assign(std::max<uint32_t>(j.P.viewCount, j.vi + 1u), gsys::JobPassView{});
    std::memcpy(&j.views[j.vi], vb, 0x480);
    j.P.pViews = j.views.data();
    j.P.pTable = nullptr;
    if (j.K.tableIndex != -1) {
        const uint32_t ti = (uint32_t)j.K.tableIndex < j.P.tableCount ? (uint32_t)j.K.tableIndex : 0u;
        j.table.assign(std::max<uint32_t>(j.P.tableCount, ti + 1u), gsys::JobPassTableEntry{});
        gsys::JobPassTableEntry& e = j.table[ti];
        std::memcpy(&e, eb, 0x18);
        const uint32_t ii = e.count > e.index ? e.index : 0u;
        j.table_items.assign(std::max<uint32_t>(e.count, ii + 1u), 0);
        std::memcpy(&j.table_items[ii], eb + 0x18, 8);
        e.pItems = j.table_items.data();
        j.P.pTable = j.table.data();
    }
    gsys::JobContextInputs in{};
    in.job = reinterpret_cast<uint64_t>(&j.holder), in.pSlots = j.slots.data(), in.coreIndex = 0;
    gsys::SetupJobContext(j.jc, j.P, j.K, in);
    gsys::CopyDrawContextValues(j.ctx, j.jc);
    j.rp.viewSlot = j.P.viewSlot, j.rp.unk09 = j.P.modeSelect, j.rp.queueFlags = j.P.queueFlags, j.rp.mainViewIndex = (int8_t)j.P.unk0b;
    j.rp.flags = j.P.flags, j.rp.viewCount = j.P.viewCount;
    j.cmd.SetBackend(&j.cmd_backend);
    j.holder.commandBuffer = j.cmd;
    j.ctx.pPass = &j.rp, j.ctx.pJob = &j.holder;
    j.ctx.instanceMask = j.jc.unk0c, j.ctx.unk4c = j.jc.rectArea;
    j.ctx.pConditionalBlock = nullptr, j.ctx.conditionalIndex = j.jc.unkC8;
    return true;
}

struct SetDrawer {
    const GuestObjects* go = nullptr;
    const ListObjects* L = nullptr;
    std::shared_ptr<ViewsObjects> views;
    gsys::InstanceSetParams params{};
    HostInstanceDrawSet S{};
    DrawerRecorder d{};
    HostInstOcclusionQuery oq{};
    struct ItemHost {
        HostInstShapeItem si{};
        gsys::JobShapeResource res{};
        gsys::JobShapeFshp fshp{};
        std::vector<gsys::LodMesh> meshes;
        std::vector<gsys::JobLodDrawList> lists;
    };
    std::map<uint64_t, ItemHost> items;
    HostInstDrawModel dm{};
    ItemHost& item_of(uint64_t SI) {
        if (const auto it = items.find(SI); it != items.end()) return it->second;
        ItemHost& h = items[SI];
        std::array<uint8_t, 0x90> b{};
        if (!go->read(SI, b.data(), b.size())) throw Missing{"a shape item (tag 12)"};
        uint64_t SL, OQ;
        std::memcpy(&SL, &b[0x68], 8), std::memcpy(&OQ, &b[0x80], 8);
        gsys::JobShapeResource& r = h.res;
        if (!SL || !go->read(SL, &r, sizeof(r))) throw Missing{"a shape item's resource [SI+0x68] 0x6a8 (tag 21)"};
        const uint64_t LL = reinterpret_cast<uint64_t>(r.pLodDrawLists);
        h.lists.assign(std::max<uint32_t>(r.lodCount, 1u), gsys::JobLodDrawList{});
        if (LL) h.lists[0].flags = need<uint8_t>(*go, LL + 0x58, "a shape's LOD 0 list [[SI+0x68]+0x638] +0x58 (tag 21's list)");
        r.pLodDrawLists = h.lists.data();
        r.pFshp = nullptr;
        const auto li = L->item_at.find(SI);
        const gsys::ShapeFshpDesc* f = li != L->item_at.end() && li->second->pSlots ? li->second->pSlots->pFshp : nullptr;
        if (f) {
            if (f->lodCount > sizeof kLodTag) throw Unreached{"an fshp with more than 16 LODs"};
            h.meshes.assign(f->pLodMeshes, f->pLodMeshes + f->lodCount);
            for (uint32_t l = 0; l < f->lodCount; l++) h.meshes[l].pIndexBuffer = &kLodTag[l];
            h.fshp.pLodMeshes = h.meshes.data(), h.fshp.lodCount = f->lodCount;
            r.pFshp = &h.fshp;
        }
        HostInstShapeItem& si = h.si;
        si.rec = &d;
        si.pModel = &dm, si.pShape = &r;
        std::memcpy(&si.shapeIndex, &b[0x18], 2), std::memcpy(&si.lodLimitBits, &b[0x1e], 2);
        std::memcpy(&si.pathFlags, &b[0x54], 4), std::memcpy(&si.instanceCount, &b[0x5c], 2);
        si.entryStride = b[0x5f];
        si.pOcclusionQuery = OQ ? &oq : nullptr;
        return h;
    }
};
std::map<uint64_t, std::unique_ptr<SetDrawer>> g_set_drawers;
std::shared_ptr<ViewsObjects> g_views_current;

void set_draws_run(const GuestObjects& go, const SceneInputs& scene, uint64_t m, const std::array<uint8_t, 0x300>& mb,
                   ListObjects& L, ViewsObjects& v, uint32_t inst) {
    DrawerTally& t = g_drawer_tally;
    std::vector<PortSetDraw>& out = g_set_draws[inst];
    out.clear();
    try {
        if (g_drawer_table.empty()) throw Missing{"the drawer table (record tag 61)"};
        auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
        const uint64_t X = u64(0x48);
        std::array<uint8_t, 0x28> xb{};
        if (!go.read(X, xb.data(), xb.size())) throw Missing{"the instance set [m+0x48] (tag 5)"};
        uint64_t xp;
        std::memcpy(&xp, &xb[8], 8);
        auto sdp = std::make_unique<SetDrawer>();
        SetDrawer& sd = *sdp;
        sd.go = &go, sd.L = &L, sd.views = g_views_current;
        gsys::InstanceSetParams& params = sd.params;
        if (xp) params.flags = need<uint16_t>(go, xp + 0x10, "the instance set's parameters [X+8] +0x10 (tag 5)");
        HostInstanceDrawSet& S = sd.S;
        S.ppInstances = v.iset.ppInstances;
        S.instanceCount = v.iset.instanceCount;
        S.viewCount = v.iset.viewCount;
        S.pVisibleLists = v.iset.pVisibleLists;
        S.pParams = xp ? &params : nullptr;
        std::memcpy(&S.drawCount, &xb[0x22], 2);
        if (S.drawCount > S.instanceCount) throw Unreached{"an instance set walking past the instances the cull built (h[X+0x22] > h[X+0x24])"};
        DrawerRecorder& d = sd.d;
        d.set = &S;
        S.rec = &d;
        sd.oq.rec = &d;
        d.locations.instanceLocation = d.locations.secondLocation = 0xffffff00u;
        d.program.pLocations = &d.locations;
        for (const InstanceHost& h : v.ihosts) {
            if (!h.guest_ubo) continue;
            const uint32_t element = ((uint32_t)(h.inst.unk88 >> 2) & 3) * h.inst.unk84 + (h.inst.unk88 & 3);
            if (!d.instance_of.emplace(std::make_pair(h.guest_ubo, element), h.guest).second)
                throw Unreached{"two instances of one uniform object member [I+0x10]"};
        }
        for (auto& [handle, u] : v.ubo_objects) u.rec = &d;
        for (auto& [handle, c] : v.cond_blocks) c.pSlotFlags = d.block_flags.data();
        sd.dm.unk48 = X;
        sd.dm.pInstanceSet = &S;
        std::memcpy(&sd.dm.blocksPerView, &mb[0xf4], 2);
        static const int kLayers[] = {SceneInputs::kPassCullDepth, SceneInputs::kPassCullColour, 0, 1, 2};
        const auto lists = g_port_lists.find(inst);
        for (const int layer : kLayers) {
            const PassCull* pcl = scene.pass_cull(layer);
            auto j = std::make_unique<JobObjects>();
            if (!pcl || !job_objects(*pcl, *j)) {
                t.left["not handed over: a layer's job context setup inputs (layer " + std::to_string(layer) + ")"]++;
                continue;
            }
            j->rp.rec = &d;
            j->cmd_backend.rec = &d;
            d.camera_view = j->ctx.viewIndex;
            const uint8_t* cb = j->view_bytes + 0x60;
            std::memcpy(d.camera.sidePlanes, cb + 0x08, 0x40), std::memcpy(&d.camera.view44, cb + 0x108, 0x40);
            std::memcpy(&d.camera.nearZ, cb + 0x1c8, 4), std::memcpy(&d.camera.farZ, cb + 0x1cc, 4);
            if (d.camera_view != j->vi) d.camera_view = 0xffffffffu;
            if (lists == g_port_lists.end()) continue;
            for (const PortShapeRecord& r : lists->second) {
                t.records++;
                if (!(r.mask & j->K.itemMask) || !r.item) {
                    t.other_pass++;
                    continue;
                }
                SetDrawer::ItemHost& ih = sd.item_of(r.item);
                PortSetDraw& pd = out.emplace_back();
                pd.layer = layer, pd.view = r.view, pd.queue = r.queue, pd.shape = r.shape;
                d.out = &pd.drawn, d.have_current = false;
                d.lists = ih.lists.data(), d.list_count = (uint32_t)ih.lists.size();
                const uint32_t lod = (r.state >> gsys::RecordState::kLodShift) & gsys::RecordState::kLodMask;
                gsys::DrawOcclusionGated(ih.si, j->ctx, lod, j->draw_flags, g_drawer_table.data());
                t.calls++, t.drawn += pd.drawn.size();
            }
        }
        t.models++;
        g_set_drawers[m] = std::move(sdp);
    } catch (const Missing& e) {
        out.clear();
        t.left["not handed over: " + e.what]++;
    } catch (const Unreached& e) {
        out.clear();
        t.left[std::string("not adapted: ") + e.hook]++;
    }
}

// ---- Region G: Unit blocks (gsys::CullCpuShapesBlocks + nn::g3d) ------------

std::map<uint32_t, PortUnitBlocks> g_port_units;

/// The image's region G defaults (record tag 58): the model vfuncs hr runs as libs' defaults
struct BlocksDefaults {
    uint64_t blocks_update = 0, unit_update = 0, shape_count = 0, material_count = 0;
};
BlocksDefaults g_blocks_defaults;

bool g_blocks_globals(const GuestObjects& go, uint32_t frame, gsys::BlocksGlobals& g) {
    g = {};
    g_blocks_defaults = {};
    bool rec = false;
    for (const GuestObjects::Range* r : go.records(GuestTag::kBlocksDefaults)) {
        if (r->bytes.size() < 32) continue;
        uint64_t w[4];
        std::memcpy(w, r->bytes.data(), 32);
        g_blocks_defaults = {w[0], w[1], w[2], w[3]};
        rec = true;
        break;
    }
    const uint64_t l = image_address(go, 0x84cb5a08);
    uint64_t l1 = 0, l2 = 0, T = 0;
    if (!rec || !l || !go.read(l, &l1, 8) || !go.read(l1, &l2, 8) || !go.read(l2 + 0xa0, &T, 8)) return false;
    for (int i = 0; i < 16; i++)
        if (!go.read(T + 0xcull * i + 4, &g.members.offset[i], 4)) return false;
    g.frameHalf = frame;
    return true;
}

struct BlocksObjects;

/// The guest model's region G vfuncs (record tag 57)
struct BlocksSlots {
    uint64_t material_count = 0, shape_count = 0, blocks_update = 0, pre_update = 0, unit_update = 0;
};

/// The model event's sink: hr has none to run
struct HostBlocksSink final : gsys::ShapeEventSink {
    bool HasListeners() const override { throw Unreached{"the model event's sink (region G, kind 5)"}; }
    void Invoke(const gsys::ShapeEventRecord&) override { throw Unreached{"the model event's sink (region G, kind 5)"}; }
};

struct HostBlocksModel final : gsys::BlocksModel {
    BlocksObjects* bo = nullptr;
    BlocksSlots slots{};
    HostBlocksSink sink{};
    int32_t GetMaterialCount() const override {
        if (slots.material_count != g_blocks_defaults.material_count)
            throw Unreached{"the model's count vfunc +0xc8 other than the default (region G)"};
        return gsys::BlocksModel::GetMaterialCount();
    }
    int32_t GetShapeCount() const override {
        if (slots.shape_count != g_blocks_defaults.shape_count)
            throw Unreached{"the model's count vfunc +0x1e8 other than the default (region G)"};
        return gsys::BlocksModel::GetShapeCount();
    }
    void PreUpdate(void*) override { throw Unreached{"the model's vfunc +0x2b0 (region G's pre-update)"}; }
    void UpdateBlocks(void* ctx, const gsys::ModelView* views, int32_t count, const gsys::BlocksGlobals& g,
                      gsys::ShapeEventRecord& rec) override {
        if (slots.blocks_update != g_blocks_defaults.blocks_update)
            throw Unreached{"the model's vfunc +0x2a8 other than g_84ca3150 (region G's update)"};
        gsys::BlocksModel::UpdateBlocks(ctx, views, count, g, rec);
    }
    void UpdateUnits(const gsys::BlocksGlobals& g) override {
        if (slots.unit_update != g_blocks_defaults.unit_update)
            throw Unreached{"the model's vfunc +0x320 other than g_84ca3160 (region G's unit update)"};
        gsys::BlocksModel::UpdateUnits(g);
    }
    void WriteWorldBillboard(void*, uint32_t view, const float colMajor[16], uint32_t copy) override;
    void WriteSkeletonPalette(void*, uint32_t copy) override;
    void WriteWorldUnits(void*, uint32_t copy) override;
    void BuildShapeList(void*, uint32_t) override {
        throw Unreached{"shape_list_build_instance 0x806002e0 (a shape's instance list, region G)"};
    }
    void WriteMaterialCopy(void* mat, uint32_t copy) override;
};

struct BlocksObjects {
    HostBlocksModel M{};
    std::vector<uint8_t> lod_blocks;
    struct ShapeEntry {
        uint16_t bone = 0;
        uint8_t blockWord30 = 0;
        uint32_t flags = 0;
        uint8_t copyCount = 0;
        uint8_t perView = 0;
        uint8_t enabled = 0;
        uint8_t viewStride = 0;
        uint64_t stagingSize = 0;
        std::vector<uint8_t> staging;
        std::vector<gsys::BlocksShapeSlot> slots;
        std::deque<std::array<uint8_t, 0x100>> blocks;
        std::vector<uint32_t> counters;
    };
    std::deque<ShapeEntry> shape_entries;
    std::vector<gsys::BlocksShapeItem> items;
    std::vector<gsys::BlocksShapeRecord> records;
    std::vector<void*> shapes, materials;
    uint8_t model_flags = 0;
    // Skeleton & billboard & palette (nn::g3d::SkeletonObj)
    nn::g3d::ResSkeleton rs{};
    std::vector<int16_t> to_bone;
    std::vector<nn::util::MatrixRowMajor4x3f> inv;
    std::vector<nn::util::MatrixColumnMajor4x3f> world_col;
    std::vector<nn::g3d::ResBone> bones;
    std::vector<nn::g3d::BoneBillboardState> bstates;
    nn::g3d::SkeletonObj skel{};
    bool has_skel = false;
    bool has_palette = false;
    std::deque<std::vector<float>> pblocks;
    bool palette_written = false;
    std::vector<uint32_t*> all_counters;
    std::vector<bool> units_mapped;
    // Materials (nn::g3d::MaterialObj)
    struct Mat {
        nn::g3d::MaterialObj obj{};
        nn::g3d::ResMaterial res{};
        nn::g3d::ResShaderParamTable tab{};
        const nn::g3d::ResShaderParamTable* tp = nullptr;
        std::vector<nn::g3d::ResShaderParam> params;
        std::vector<int32_t> offs;
        std::vector<uint32_t> shared_mask, dshared, dcopies;
        std::deque<std::vector<uint8_t>> blocks;
        std::vector<uint8_t> values;
        uint64_t block_size = 0;
        int32_t copy_count = 0;
        int32_t words = 0;
        uint8_t dirty_flags = 0;
        uint8_t copy_dirty = 0;
    };
    std::deque<Mat> mats;
    std::vector<int> mat_index;
    uint32_t materials_written = 0;
};

void write_shape_world_block(BlocksObjects::ShapeEntry& se, uint32_t view, const nn::util::MatrixColumnMajor4x3f& m, uint32_t copy) {
    if (!se.enabled || se.slots.empty()) return;
    const uint32_t slot_idx = se.perView ? (copy + view * se.viewStride) : copy;
    if (slot_idx >= se.slots.size()) return;
    gsys::BlocksShapeSlot& sl = se.slots[slot_idx];
    if (!sl.pCpuMap) return;
    if (sl.pMapCounter) *sl.pMapCounter += 1;
    // Write 3x4 row-major world matrix (+0x00..+0x2f) from 4x3 column-major
    float rows[12] = {
        m.c[0].x, m.c[1].x, m.c[2].x, m.c[3].x,
        m.c[0].y, m.c[1].y, m.c[2].y, m.c[3].y,
        m.c[0].z, m.c[1].z, m.c[2].z, m.c[3].z,
    };
    std::memcpy(sl.pCpuMap, rows, 0x30);
    const uint32_t w30 = se.blockWord30;
    std::memcpy(sl.pCpuMap + 0x30, &w30, 4);
    if (!se.staging.empty()) {
        std::memcpy(sl.pCpuMap + 0x40, se.staging.data(), std::min<size_t>(se.staging.size(), 0xc0));
    }
}

void HostBlocksModel::WriteWorldBillboard(void*, uint32_t view, const float colMajor[16], uint32_t copy) {
    if (!bo || bo->M.billboard != gsys::BlocksModel::kBillboardModel || bo->shape_entries.empty()) return;
    if (bo->bones.empty() || bo->bstates.empty())
        throw Unreached{"shape_world_write_billboard without the skeleton's bones / records (tag 60)"};
    nn::util::MatrixColumnMajor4x3f cam{};
    std::memcpy(&cam, colMajor, sizeof cam);
    int32_t cached = -1;
    nn::util::MatrixColumnMajor4x3f a{};
    for (BlocksObjects::ShapeEntry& se : bo->shape_entries) {
        if (se.blockWord30 != 0 && !(bo->model_flags & 1u)) continue;
        if (!se.perView) continue;
        const uint32_t bone = se.bone;
        const nn::g3d::ResBone& b = bo->bones[bone];
        if ((b.flags & nn::g3d::ResBone::BillboardModeMask) == 0) {
            write_shape_world_block(se, view, bo->world_col[bone], copy);
            continue;
        }
        const uint32_t parent = b.parentIndex;
        if (parent == nn::g3d::ResBone::InvalidIndex) {
            if (cached != (int32_t)bone) {
                bo->skel.CalculateBillboardMtx(&a, cam, (int32_t)bone, true);
                cached = (int32_t)bone;
            }
            write_shape_world_block(se, view, a, copy);
            continue;
        }
        if (cached != (int32_t)parent) {
            bo->skel.CalculateBillboardMtx(&a, cam, (int32_t)parent, false);
            cached = (int32_t)parent;
        }
        const nn::util::MatrixColumnMajor4x3f& w = bo->world_col[bone];
        nn::util::MatrixColumnMajor4x3f mm{};
        nn::util::MatrixMultiply(&mm, a, w);
        write_shape_world_block(se, view, mm, copy);
    }
}

void HostBlocksModel::WriteSkeletonPalette(void*, uint32_t copy) {
    if (!bo || !bo->has_palette || copy >= bo->pblocks.size())
        throw Unreached{"f_8002a5a0 without the skeleton's palette inputs (tag 60)"};
    bo->skel.CalculateMtxBlock(bo->pblocks[copy].data());
    bo->palette_written = true;
}

void HostBlocksModel::WriteWorldUnits(void*, uint32_t copy) {
    if (!bo) return;
    for (uint32_t* c : bo->all_counters) *c = 0;
    for (BlocksObjects::ShapeEntry& se : bo->shape_entries) {
        const bool gate = se.blockWord30 == 0 || (bo->model_flags & 1u);
        if (gate && !se.perView && se.bone < bo->world_col.size()) {
            write_shape_world_block(se, 0, bo->world_col[se.bone], copy);
        }
        if ((se.flags & nn::g3d::ShapeObj::Flag_WeightsMask) == nn::g3d::ShapeObj::Flag_WeightsMask)
            throw Unreached{"shape_weights_write f_814e7dc0 (a shape's weight words)"};
    }
    bo->units_mapped.assign(bo->all_counters.size(), false);
    for (size_t i = 0; i < bo->all_counters.size(); i++) bo->units_mapped[i] = *bo->all_counters[i] != 0;
}

void HostBlocksModel::WriteMaterialCopy(void* mat, uint32_t copy) {
    if (!bo || !mat) return;
    auto& x = *static_cast<BlocksObjects::Mat*>(mat);
    if (!x.block_size || copy >= x.blocks.size()) return;
    if (x.dirty_flags & nn::g3d::MaterialDirtyState::Flag_SharedPending) {
        for (int32_t c = 0; c < x.copy_count; c++)
            for (int32_t w = 0; w < x.words; w++) x.dcopies[(size_t)c * x.words + w] |= x.dshared[w];
        std::fill(x.dshared.begin(), x.dshared.end(), 0u);
        x.dirty_flags &= ~nn::g3d::MaterialDirtyState::Flag_SharedPending;
        x.copy_dirty = 0xffu;
    }
    const uint32_t bit = 1u << (copy & 31);
    if (!(bit & x.copy_dirty) && !x.res.IsAlwaysWrite()) return;
    x.copy_dirty = static_cast<uint8_t>(x.copy_dirty & ~bit);
    x.obj.CalculateMaterial((int32_t)copy, x.blocks[copy].data());
    std::fill(x.dcopies.begin() + (size_t)copy * x.words, x.dcopies.begin() + (size_t)(copy + 1) * x.words, 0u);
    bo->materials_written++;
}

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
    x.params.assign(np ? np : 1, {});
    uint32_t vmax = 0;
    if (np) {
        bool found = false;
        for (const GuestObjects::Range* r : go.records(GuestTag::kMaterialRecords)) {
            if (r->bytes.size() < 16 + 0x18ull * np || q(r->bytes.data(), 0) != recs || q(r->bytes.data(), 8) != np) continue;
            for (uint32_t i = 0; i < np; i++) {
                const uint8_t* p = r->bytes.data() + 16 + 0x18ull * i;
                uint16_t off = 0;
                std::memcpy(&off, p + 0x10, 2);
                x.params[i].SetOffset(off);
                x.params[i].SetType(static_cast<nn::g3d::ResShaderParam::Type>(p[0x12]));
                x.params[i].InstallDefaultConverter();
                vmax = std::max<uint32_t>(vmax, off);
            }
            found = true;
            break;
        }
        if (!found) return why = "the parameter records (record tag 79)", false;
    }
    x.tab.Initialize(x.params.data(), np);
    x.tp = &x.tab;
    const uint32_t words = (np + 31u) / 32u;
    x.offs.assign(np ? np : 1, -1), x.shared_mask.assign(words ? words : 1, 0);
    if (np && !go.read(q(sb.data(), 0x60), x.offs.data(), 4ull * np, T)) return why = "the block offsets [sh+0x60]", false;
    if (np && !go.read(q(sb.data(), 0x80), x.shared_mask.data(), 4ull * words, T)) return why = "the shading's mask [sh+0x80]", false;
    uint16_t always_write = 0;
    std::memcpy(&always_write, &sb[0xa4], 2);
    x.res.Initialize(&x.tp, x.offs.data(), x.shared_mask.data(), always_write);

    std::memcpy(&x.copy_count, &mb[0x20], 4), std::memcpy(&x.words, &mb[0x24], 4);
    x.dirty_flags = mb[0x2c], x.copy_dirty = mb[0x2d];
    if (x.copy_count < 1 || x.copy_count > 8 || x.words < 1 || x.words >= 64) return why = "the dirty state's counts", false;
    x.dshared.assign((size_t)x.words, 0), x.dcopies.assign((size_t)x.words * x.copy_count, 0);
    if (!go.read(q(mb.data(), 0x10), x.dshared.data(), 4ull * x.words, T) || !go.read(q(mb.data(), 0x18), x.dcopies.data(), 4ull * x.dcopies.size(), T))
        return why = "the dirty masks [M+0x10] / [M+0x18]", false;
    x.block_size = q(mb.data(), 0x60);
    if (!x.block_size || x.block_size > 0x1000) return why = "a material block over 0x1000 bytes or none", false;

    const uint64_t bufs = q(mb.data(), 0x40);
    for (int32_t c = 0; c < x.copy_count; c++) {
        uint8_t bflags = 0;
        uint64_t NB = 0, pool = 0, off = 0, cpu = 0, mem = 0;
        if (!go.read(bufs + 0x48ull * c + 1, &bflags, 1, T) || !go.read(bufs + 0x48ull * c + 8, &NB, 8, T) || !NB ||
            !go.read(NB + 8, &pool, 8, T) || !go.read(NB + 0x10, &off, 8, T) || !pool || !go.read(pool + 0x20, &cpu, 8, T) || !go.read(pool + 8, &mem, 8, T))
            return why = "a copy's buffer record, NVNbuffer or pool [M+0x40]", false;
        std::vector<uint8_t>& blk = x.blocks.emplace_back(x.block_size + 0x40, 0);
        if (!go.read((cpu ? cpu : mem) + off, blk.data(), x.block_size, T)) return why = "a copy's block at its pool's CPU mapping (dev 3)", false;
    }
    x.values.assign(vmax + 0x40, 0);
    if (np && !go.read(q(mb.data(), 0x48), x.values.data(), x.values.size(), T)) return why = "the value store [M+0x48]", false;
    x.obj.Initialize(&x.res, x.values.data(), x.dcopies.data(), x.copy_count, x.words);
    return true;
}

void g_run(const GuestObjects& go, uint64_t m, const gsys::BlocksGlobals& g, ViewsObjects& v, int32_t count, uint32_t inst) {
    auto B = std::make_unique<BlocksObjects>();
    std::array<uint8_t, 0x300> mb{};
    if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
    auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
    HostBlocksModel& M = B->M;
    bool cls = false;
    for (const GuestObjects::Range* r : go.records(GuestTag::kBlocksClass)) {
        if (r->bytes.size() < 48) continue;
        uint64_t w[6];
        std::memcpy(w, r->bytes.data(), 48);
        if (w[0] != m) continue;
        M.slots = {w[1], w[2], w[3], w[4], w[5]};
        cls = true;
        break;
    }
    if (!cls) throw Missing{"the model's region G vtable slots (record tag 57)"};
    M.pEventSink = &M.sink;
    std::memcpy(&M.viewResult, &mb[0x0c], 4), std::memcpy(&M.state, &mb[0x12], 2), std::memcpy(&M.ring, &mb[0x14], 2);
    M.cameraIndex = need<uint8_t>(go, u64(0x38) + 0x22, "the pass bits [m+0x38] (tag 3)");
    uint32_t nvi = 0;
    for (int32_t i = 0; i < count; i++) nvi = std::max<uint32_t>(nvi, v.views[i].viewIndex + 1u);
    B->lod_blocks.resize(0x100ull * nvi);
    if (nvi && !go.read(u64(0x40), B->lod_blocks.data(), B->lod_blocks.size())) throw Missing{"the LOD blocks [m+0x40] 0x100 per view index"};
    M.pLodBlocks = B->lod_blocks.data();
    M.pInstanceSet = reinterpret_cast<const void*>(u64(0x48));
    M.billboard = mb[0xf1];
    B->model_flags = mb[0x150];
    std::memcpy(&M.shapeCount, &mb[0xf4], 2), std::memcpy(&M.materialCount, &mb[0xf6], 2);
    std::memcpy(M.offset, &mb[0x2d0], 12), std::memcpy(M.translation, &mb[0x2ec], 12);
    std::memcpy(&M.lodMask, &mb[0x2f8], 4), std::memcpy(&M.placementFlags, &mb[0x2fc], 2);
    const uint32_t ns = M.shapeCount;
    const uint32_t cur = M.ring & nn::g3d::RingState::CopyMask;
    const uint32_t ncopy = ((M.ring >> 2) & 3) ? ((M.ring >> 2) & 3) : 1;

    const uint64_t EN = u64(0x100);
    B->items.resize(ns);
    for (uint32_t s = 0; s < ns; s++) {
        std::array<uint8_t, 0x70> eb{};
        if (!go.read(EN + 0x70ull * s, eb.data(), eb.size())) throw Missing{"a shape entry [m+0x100] (tag 13)"};
        auto e64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &eb[off], 8); return x; };
        BlocksObjects::ShapeEntry& se = B->shape_entries.emplace_back();
        se.bone = need<uint16_t>(go, e64(0) + 0x54, "a shape entry's fshp [E+0] (tag 56)");
        se.blockWord30 = need<uint8_t>(go, e64(0) + 0x5a, "a shape entry's fshp [E+0] (tag 56)");
        std::memcpy(&se.flags, &eb[8], 4);
        se.copyCount = eb[0xc], se.perView = eb[0xd], se.enabled = eb[0xe], se.viewStride = eb[0xf];
        if (const uint64_t SL = e64(0x20)) {
            const uint32_t n = se.perView ? (uint32_t)(se.copyCount ? se.copyCount : 1) * (se.viewStride ? se.viewStride : 1) : ncopy;
            se.slots.resize(n);
            se.counters.assign(n, 0);
            for (uint32_t k = 0; k < n; k++) {
                const uint64_t NB = need<uint64_t>(go, SL + 0x48ull * k + 8, "a shape entry's slot records [E+0x20] (tag 59)");
                const uint64_t pool = need<uint64_t>(go, NB + 8, "a slot's NVNbuffer (tag 59)");
                const uint64_t off = need<uint64_t>(go, NB + 0x10, "a slot's NVNbuffer (tag 59)");
                const uint64_t cpu = need<uint64_t>(go, pool + 0x20, "a slot buffer's pool (tag 59)"), mem = need<uint64_t>(go, pool + 8, "a slot buffer's pool (tag 59)");
                std::array<uint8_t, 0x100>& blk = se.blocks.emplace_back();
                if (!go.read((cpu ? cpu : mem) + off, blk.data(), blk.size())) throw Missing{"a slot's block at its pool's CPU mapping (tag 59, dev 3)"};
                se.slots[k].pCpuMap = blk.data();
                se.slots[k].pMapCounter = &se.counters[k];
                B->all_counters.push_back(&se.counters[k]);
            }
        }
        se.stagingSize = e64(0x58);
        const int64_t sz = ((int64_t)(se.stagingSize << 30) >> 30) & ~3ll;
        if (sz > 0) {
            if (sz > 0x100) throw Unreached{"a shape entry's staging over 0x100 bytes"};
            se.staging.resize((size_t)sz);
            if (!go.read(e64(0x50), se.staging.data(), se.staging.size())) throw Missing{"a shape entry's staging [E+0x50] (tag 59)"};
        }
        B->items[s].copyCount = se.copyCount;
        B->items[s].perView = se.perView;
        B->items[s].viewStride = se.viewStride;
        B->items[s].pSlots = se.slots.empty() ? nullptr : se.slots.data();
    }
    M.pItems = B->items.data();
    B->records.resize(ns);
    if (ns && !go.read(u64(0x160), B->records.data(), ns * sizeof(gsys::BlocksShapeRecord)))
        throw Missing{"the shape records [m+0x160] (tag 59)"};
    M.pRecords = B->records.data();
    B->shapes.resize(ns);
    if (const uint64_t SH = u64(0x158))
        for (uint32_t s = 0; s < ns; s++) B->shapes[s] = reinterpret_cast<void*>(need<uint64_t>(go, SH + 8ull * s, "the shape item pointers [m+0x158] (tag 11)"));
    M.ppShapes = B->shapes.data();

    B->materials.assign(M.materialCount, nullptr);
    B->mat_index.assign(M.materialCount, -1);
    for (uint32_t k = 0; k < M.materialCount; k++) {
        uint64_t MA = 0;
        if (const uint64_t mp = u64(0x110)) {
            if (!go.read(mp + 8ull * k, &MA, 8, GuestTag::kMaterialCopy)) MA = 0;
        } else if (const uint64_t ma = u64(0x108))
            MA = ma + 0x80ull * k;
        std::string why;
        BlocksObjects::Mat& x = B->mats.emplace_back();
        if (MA && g_material(go, MA, x, why)) {
            B->materials[k] = &x, B->mat_index[k] = (int)B->mats.size() - 1;
            g_material_stats.built++;
        } else {
            g_material_stats.missing++, g_material_stats.why[MA ? why : std::string("the material's address")]++;
        }
    }
    M.ppMaterials = B->materials.data();

    if (const uint64_t S = u64(0xf8)) {
        std::array<uint8_t, 0x48> sb{};
        if (!go.read(S, sb.data(), sb.size())) throw Missing{"the skeleton [m+0xf8] (tag 60)"};
        auto s64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &sb[off], 8); return x; };
        const uint64_t R = s64(0);
        std::array<uint8_t, 0x40> rb{};
        if (!R || !go.read(R, rb.data(), rb.size())) throw Missing{"the skeleton's resource [S] (tag 60)"};
        uint16_t nb, smooth, rigid;
        std::memcpy(&nb, &rb[0x38], 2), std::memcpy(&smooth, &rb[0x3a], 2), std::memcpy(&rigid, &rb[0x3c], 2);
        B->world_col.resize(nb);
        if (nb && !go.read(s64(0x20), B->world_col.data(), 0x40ull * nb)) throw Missing{"the skeleton's bone world [S+0x20] (tag 60)"};
        B->has_skel = true;
        std::vector<uint8_t> bb(0x58ull * nb), cb(0x60ull * nb);
        if (nb && go.read(s64(0x10), bb.data(), bb.size()) && go.read(s64(0x18), cb.data(), cb.size())) {
            B->bones.resize(nb), B->bstates.resize(nb);
            for (uint32_t b = 0; b < nb; b++) {
                std::memcpy(&B->bones[b].parentIndex, &bb[0x58ull * b + 0x28], 2);
                std::memcpy(&B->bones[b].flags, &bb[0x58ull * b + 0x2e], 2);
                std::memcpy(&B->bstates[b].direction, &cb[0x60ull * b + 0x30], 8);
            }
        }
        uint64_t TB, IV;
        std::memcpy(&TB, &rb[0x18], 8), std::memcpy(&IV, &rb[0x20], 8);
        B->to_bone.resize((size_t)smooth + rigid), B->inv.resize(smooth);
        const uint64_t bsize = s64(0x40);
        if ((B->to_bone.empty() || go.read(TB, B->to_bone.data(), 2 * B->to_bone.size())) && (!smooth || go.read(IV, B->inv.data(), 0x30ull * smooth))) {
            B->rs.matrixToBone = B->to_bone.data(), B->rs.inverseModel = B->inv.data();
            B->rs.boneCount = nb, B->rs.smoothCount = smooth, B->rs.rigidCount = rigid;
            if (bsize > 0x100000) throw Unreached{"a skeleton palette block over 1 MiB"};
            bool ok = true;
            for (uint32_t c = 0; c < ncopy; c++) {
                uint8_t flag = 0;
                ok &= go.read(s64(0x38) + 0x48ull * c + 1, &flag, 1);
                B->pblocks.emplace_back((bsize + 3) / 4);
            }
            if (ok) B->has_palette = true;
        }
        B->skel.Initialize(&B->rs, B->world_col.data(), B->bones.empty() ? nullptr : B->bones.data(),
                           B->bstates.empty() ? nullptr : B->bstates.data(), nullptr, bsize);
    }
    M.pShapeModel = B.get();
    B->M.bo = B.get();

    gsys::ShapeEventRecord rec{};
    gsys::CullCpuShapesBlocks(M, nullptr, need<uint32_t>(go, m + 0x3bf8, "w[m+0x3bf8] (tag 2)"), v.views.data(), count, g, rec);

    PortUnitBlocks& out = g_port_units[inst];
    out = {};
    size_t ci = 0;
    for (uint32_t s = 0; s < ns; s++) {
        const BlocksObjects::ShapeEntry& se = B->shape_entries[s];
        if (se.slots.empty()) continue;
        const size_t base = ci;
        ci += se.slots.size();
        if (cur >= se.slots.size() || B->units_mapped.size() <= base + cur || !B->units_mapped[base + cur]) continue;
        PortUnitBlocks::Shape& x = out.shapes[(uint16_t)s];
        std::memcpy(x.block.data(), se.slots[cur].pCpuMap, 0x100);
        x.staging = (uint32_t)(((int64_t)(se.stagingSize << 30) >> 30) & ~3ll);
    }
    if (B->palette_written && cur < B->pblocks.size()) out.palette = B->pblocks[cur];
    for (uint32_t k = 0; k < B->mat_index.size(); k++) {
        if (B->mat_index[k] < 0) continue;
        const BlocksObjects::Mat& x = B->mats[(size_t)B->mat_index[k]];
        if (cur >= x.blocks.size()) continue;
        out.materials[(uint16_t)k].assign(x.blocks[cur].begin(), x.blocks[cur].begin() + (ptrdiff_t)x.block_size);
    }
    g_material_stats.written += B->materials_written;
}

// ---- Instance globals, build_instances, build_views, HostQuery --------------

gsys::ModelInstanceCullGlobals g_instance_globals{};
bool g_instance_globals_ok = false;

void instance_globals(const GuestObjects& go, uint32_t frame) {
    g_instance_globals = {};
    g_instance_globals_ok = false;
    g_instance_globals.frameParity = frame;
    const uint64_t d = image_address(go, 0x84cb56e0), f = image_address(go, 0x84cb4fa8), l = image_address(go, 0x84cb5a08);
    uint64_t l1 = 0, l2 = 0, l3 = 0;
    gsys::LodFlushGlobals& g = g_instance_globals.lodFlush;
    if (!d || !f || !l || !go.read(d, &g_default_alignment_fn, 8) || !go.read(f, &g_field_alignment_fn, 8)) return;
    if (!go.read(l, &l1, 8) || !go.read(l1, &l2, 8) || !go.read(l2 + 0xa0, &l3, 8) || !go.read(l3 + 0x64, &g.lodMemberOffset, 4)) return;
    g_instance_globals_ok = true;
}

void lod_params(const GuestObjects& go, uint64_t QA, gsys::ModelInfo& Q, const char* what) {
    // (the snapshot takes the first 0x90 bytes; the LOD choice reads nothing after them)
    if (!go.read(QA, &Q, NN_OFFSETOF(gsys::ModelInfo, unk90))) throw Missing{what};
}

const gsys::ResourceLoadState* load_state(const GuestObjects& go, uint64_t A, InstanceHost& h) {
    if (!A) return nullptr;
    gsys::ResourceLoadState& s = h.states.emplace_back();
    if (!go.read(A, &s, sizeof(s))) {
        h.states.pop_back();
        throw Missing{"a resource load state (0x168 bytes)"};
    }
    return &s;
}

void build_instances(const GuestObjects& go, uint64_t, const std::array<uint8_t, 0x300>& mb, const CallObjects& o,
                     uint32_t nvi, ViewsObjects& v) {
    auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
    const uint64_t X = u64(0x48);
    std::array<uint8_t, 0xa0> xb{};
    if (!go.read(X, xb.data(), xb.size())) throw Missing{"the instance set [m+0x48] (tag 5)"};
    uint64_t arr;
    std::memcpy(&arr, &xb[0x10], 8);
    const gsys::ShapePrepareInstanceSet& PS = o.set;
    gsys::ModelInstanceSet& S = v.iset;
    S.instanceCount = PS.liveEnd;
    std::memcpy(&S.viewCount, &xb[0x30], 4);
    v.vlists.assign(std::max<uint32_t>(S.viewCount, 1u), gsys::ModelVisibleList{});
    S.pVisibleLists = v.vlists.data();
    v.X.instanceCount = PS.liveEnd;
    std::memcpy(v.X.box, &PS.bounds, sizeof(PS.bounds)), std::memcpy(v.X.sphere, &PS.sphere, sizeof(PS.sphere));
    v.X.pCullSet = &S;
    v.vm.pInstanceSet = &v.X;

    auto resolve_qblock = [&](uint64_t addr) -> gsys::QueryBlock* {
        if (!addr || !v.ring || !v.ring_address || addr < v.ring_address) return nullptr;
        const uint64_t off = addr - v.ring_address;
        if (off % 0x80 || off / 0x80 >= v.ring_count) return nullptr;
        return &v.ring[off / 0x80];
    };

    const uint32_t n = S.instanceCount;
    v.iptrs.assign(n, nullptr);
    for (uint32_t k = 0; k < n; k++) {
        const uint64_t I = need<uint64_t>(go, arr + 8ull * k, "the instance pointers (tag 6)");
        InstanceHost& h = v.ihosts.emplace_back();
        h.guest = I;
        gsys::ModelInstance& in = h.inst;
        if (!I || !go.read(I, &in, sizeof(in))) throw Missing{"an instance (tag 7)"};
        const uint64_t VR = reinterpret_cast<uint64_t>(in.pViewRecords);
        h.guest_ubo = reinterpret_cast<uint64_t>(in.pUniformBlock);
        const uint64_t RA = reinterpret_cast<uint64_t>(in.pResource);
        const uint64_t WS = reinterpret_cast<uint64_t>(in.pWorldSphere);
        h.guest_cond = reinterpret_cast<uint64_t>(in.pConditionalBlock);
        in.pViewRecords = nullptr;
        in.pUniformBlock = nullptr;
        in.pResource = nullptr;
        in.unk20 = 0;
        in.pWorldSphere = nullptr;
        in.pConditionalBlock = nullptr;
        if (!(PS.flags & gsys::ShapeInstanceSetFlag::kDone) && k < o.insts.size()) {
            const gsys::SetInstance& si = o.insts[k];
            in.flags = si.flags, in.unk78 = si.dirtyMask;
            h.sphere = o.inst_spheres[k];
        } else if (!go.read(WS, h.sphere.data(), 16)) {
            throw Missing{"an instance's world sphere [I+0x28]"};
        }
        in.pWorldSphere = h.sphere.data();
        h.records.resize(nvi);
        for (const gsys::ModelView& w : v.views) {
            const uint64_t ra = VR + 0x40ull * w.viewIndex;
            gsys::InstanceViewRecord& r = h.records[w.viewIndex];
            if (!VR || !go.read(ra, &r, sizeof(r))) throw Missing{"an instance's view record [I+8] + 0x40 per view index"};
            const uint64_t src = reinterpret_cast<uint64_t>(r.pLodSource);
            if (src == ra + 0x14) r.pLodSource = &r.lod;
            else if (src) r.pLodSource = &h.forced.emplace_back(need<uint8_t>(go, src, "an instance record's forced LOD byte [R+0]"));
            else r.pLodSource = nullptr;
            r.pQueryBlock = resolve_qblock(reinterpret_cast<uint64_t>(r.pQueryBlock));
            r.pPreviousBlock = resolve_qblock(reinterpret_cast<uint64_t>(r.pPreviousBlock));
        }
        in.pViewRecords = h.records.data();
        if (h.guest_cond) {
            h.has_near = true;
            if ((in.flags >> gsys::ModelInstanceFlag::kEntryFrom90Bit) & 1)
                h.near.nearViews = need<uint16_t>(go, h.guest_cond + 0x12, "an instance's depth bits [I+0x90] +0x12 (tag 24)");
            gsys::InstanceConditionalBlock& c = v.cond_blocks[h.guest_cond];
            c.nearViews = h.near.nearViews;
            in.pConditionalBlock = &c;
        }
        if (h.guest_ubo) {
            HostUniformObject& u = v.ubo_objects[h.guest_ubo];
            u.handle = h.guest_ubo;
            std::array<uint8_t, 0x90> bb{};
            if (!go.read(h.guest_ubo, bb.data(), bb.size())) throw Missing{"an instance's buffer [I+0x10] (0x90 bytes)"};
            uint64_t vt, pool, pool_offset;
            uint32_t size, storage_alignment;
            uint16_t elements;
            std::memcpy(&vt, &bb[0], 8), std::memcpy(&pool, &bb[0x30], 8), std::memcpy(&pool_offset, &bb[0x20], 8);
            std::memcpy(&size, &bb[0x40], 4), std::memcpy(&elements, &bb[0x48], 2), std::memcpy(&storage_alignment, &bb[0x88], 4);
            u.alignment_fn = need<uint64_t>(go, vt + 0x28, "an instance buffer's vtable slot [[I+0x10]]+0x28");
            u.SetSize(size), u.SetElementCount(elements), u.SetCopies(bb[0x4a]), u.SetBaseAddress(0);
            u.SetMemoryPoolOffset(pool_offset), u.SetAlignment(storage_alignment);
            u.SetMemoryPool(pool ? &v.host_pool : nullptr);
            const uint32_t a = u.alignment_fn == g_field_alignment_fn ? std::max<uint32_t>(storage_alignment, 1u) : 0x100u;
            const uint64_t stride = ((uint64_t)size + a - 1) / a * a + a;
            const uint64_t slot = ((uint64_t)((in.unk88 >> 2) & 3)) * in.unk84 + (in.unk88 & 3);
            const size_t need_bytes = stride * (slot + 1) + v.cg.lodFlush.lodMemberOffset + 4;
            if (u.map.size() < need_bytes) u.map.resize(need_bytes, 0);
            u.SetCpuAddress(u.map.data());
            in.pUniformBlock = &u;
        }
        if (!RA) throw Unreached{"an instance without a resource [I+0x18]"};
        in.pResource = &h.res;
        const uint64_t SA = need<uint64_t>(go, RA + 0x68, "an instance resource's slot [[I+0x18]+0x68]");
        if (SA) {
            if (!go.read(SA, &h.slot, sizeof(h.slot))) throw Missing{"a resource slot (0x40 bytes)"};
            h.res.pSlot = &h.slot;
            const uint64_t OA = reinterpret_cast<uint64_t>(h.slot.pOwner);
            const uint64_t HA = reinterpret_cast<uint64_t>(h.slot.pHandle);
            h.slot.pOwner = nullptr;
            h.slot.pHandle = nullptr;
            if (OA) {
                h.slot.pOwner = &h.owner;
                h.loaded = need<uint8_t>(go, need<uint64_t>(go, OA + 0xa0, "a resource owner +0xa0"), "a resource owner's loaded byte [[O+0xa0]]");
                h.owner.pLoaded = &h.loaded;
                if (h.loaded && HA) {
                    if (!go.read(HA, &h.handle, sizeof(h.handle))) throw Missing{"a resource handle (0x40 bytes)"};
                    h.slot.pHandle = &h.handle;
                    gsys::ResourceHandle& H = h.handle;
                    const uint64_t UA = reinterpret_cast<uint64_t>(H.pUnit);
                    const uint64_t st = reinterpret_cast<uint64_t>(H.pState);
                    const uint64_t dp = reinterpret_cast<uint64_t>(H.pDependencies);
                    H.pUnit = nullptr;
                    H.pState = load_state(go, st, h);
                    if (H.dependencyCount < 0 || H.dependencyCount > 4096) throw Unreached{"a resource handle's dependency count"};
                    h.deps.resize(H.dependencyCount);
                    for (int32_t d = 0; d < H.dependencyCount; d++) {
                        gsys::ResourceDependency& D = h.deps[d];
                        if (!go.read(dp + 0x28ull * d, &D, sizeof(D))) throw Missing{"a resource dependency (0x28 bytes)"};
                        D.pState = load_state(go, reinterpret_cast<uint64_t>(D.pState), h);
                    }
                    H.pDependencies = h.deps.data();
                    if (UA) {
                        H.pUnit = &h.unit;
                        const uint64_t PA = need<uint64_t>(go, UA + 0x78, "a resource's unit +0x78");
                        if (PA) {
                            h.unit.pParams = &h.up;
                            const uint64_t QA = need<uint64_t>(go, PA + 0x18, "a resource unit's parameters [[U+0x78]+0x18]");
                            if (QA) {
                                lod_params(go, QA, h.Q, "a resource unit's LOD parameters (0x90 bytes)");
                                h.up.pInfo = &h.Q;
                            }
                        }
                    }
                }
            }
        }
        v.ihost_of[&in] = &h;
        v.iptrs[k] = &in;
    }
    S.ppInstances = v.iptrs.data();

    v.itables.assign(nvi, gsys::ModelLodBlock{});
    const uint64_t LB = u64(0x40);
    for (const gsys::ModelView& w : v.views)
        if (!go.read(LB + sizeof(gsys::ModelLodBlock) * w.viewIndex, &v.itables[w.viewIndex], sizeof(gsys::ModelLodBlock))) throw Missing{"a LOD block [m+0x40] (tag 4)"};
    gsys::ModelInstanceCullModel& M = v.icm;
    v.icm.vo = &v;
    M.queryFlags = v.vm.queryFlags, M.lodCount = v.vm.lodCount, M.pParams = &v.params;
    M.pLodBlocks = v.itables.data(), M.pInstanceSet = &S, M.pLodOwner = v.vm.pLodOwner, M.pQueryObject = &v.qobj;
    v.rset.recordCount = v.k.readbackCount, v.rset.pRecords = v.k.pReadback;
}

void build_views(const GuestObjects& go, const SceneInputs& scene, uint64_t m, uint64_t views, uint32_t count, uint64_t ctx,
                 uint32_t index, const CallObjects& o, const ViewOccluder* occ, ViewsObjects& v) {
    std::array<uint8_t, 0x300> mb{};
    if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
    auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
    const uint32_t F = o.fr.flags & 0xffff;
    if (o.model.state & (gsys::ModelQueryFlag::kMoveSphere | gsys::ModelQueryFlag::kMoveBox))
        throw Unreached{"the query object's gate and adjust ([m+0x90], h[m+0x12] bits 2 / 3)"};

    v.views.resize(count);
    for (uint32_t i = 0; i < count; i++) {
        const uint64_t V = views + 0x830ull * i;
        gsys::ModelView& w = v.views[i];
        if (!go.read(V, &w, sizeof(w))) throw Missing{"a view (tag 15)"};
        for (int k2 = 0; k2 < 28; k2++) {
            const uint64_t C = reinterpret_cast<uint64_t>(w.ppCameras[k2]);
            w.ppCameras[k2] = nullptr;
            if (C) {
                try {
                    w.ppCameras[k2] = camera(go, C, v);
                } catch (const Missing&) {
                }
            }
        }
        const uint64_t O = reinterpret_cast<uint64_t>(w.pOccluder);
        w.pOccluder = nullptr;
        if (w.viewIndex == 0) g_main_occluder = O;
        if ((F >> gsys::ModelCullFlags::kOccluderBit) & 1) {
            if (!O) w.pOccluder = nullptr;
            else if (!occ || w.viewIndex != 0) throw Missing{"the view's occluder [V+0x818] (SceneInputs::engine_occluder, view 0's)"};
            else if (occ->occ.projectionMode >= 3) throw Unreached{"an occluder projection mode b[O+0x6de] >= 3 (the stale rectangle)"};
            else w.pOccluder = &occ->occ;
        }
    }

    const uint64_t P = u64(0x38);
    std::array<uint8_t, 0x40> pb{};
    if (!go.read(P, pb.data(), pb.size())) throw Missing{"the pass bits [m+0x38] (tag 3)"};
    v.params.cameraIndex = pb[0x22], v.params.lodBias = (int8_t)pb[0x23], v.params.flags = pb[0x24];
    v.params.cullBits = (uint8_t)o.bits.viewFlags;
    v.params.unk31 = pb[0x31];
    for (const gsys::ModelView& w : v.views)
        if (!w.ppCameras[v.params.cameraIndex]) throw Missing{"the model's camera record [V+0x18+8k] (tag 16)"};
    gsys::ViewsModel& M = v.vm;
    v.vm.vo = &v;
    M.pSelf = &v.vm;
    M.pQueryObject = &v.qobj;
    M.flags = o.model.cullFlags, M.queryFlags = o.model.state, M.lodCount = mb[0x17];
    M.pParams = &v.params;

    auto resolve_qblock = [&](uint64_t addr) -> gsys::QueryBlock* {
        if (!addr || !v.ring || !v.ring_address || addr < v.ring_address) return nullptr;
        const uint64_t off = addr - v.ring_address;
        if (off % 0x80 || off / 0x80 >= v.ring_count) return nullptr;
        return &v.ring[off / 0x80];
    };

    uint32_t nvi = 0;
    for (const gsys::ModelView& w : v.views) nvi = std::max<uint32_t>(nvi, (uint32_t)w.viewIndex + 1);
    v.blocks.resize(nvi);
    const uint64_t LB = u64(0x40);
    for (const gsys::ModelView& w : v.views) {
        const uint64_t T = LB + 0x100ull * w.viewIndex;
        gsys::ModelLodBlock& B = v.blocks[w.viewIndex];
        if (!LB || !go.read(T, &B, sizeof(B))) throw Missing{"a LOD block [m+0x40] (tag 4)"};
        gsys::InstanceViewRecord& r = B.record;
        const uint64_t src = reinterpret_cast<uint64_t>(r.pLodSource);
        if (src == T + 0x64) r.pLodSource = &r.lod;
        else if (src) r.pLodSource = &v.forced_lods.emplace_back(need<uint8_t>(go, src, "a LOD block's forced LOD byte [T+0x50]"));
        else r.pLodSource = nullptr;
        r.pQueryBlock = resolve_qblock(reinterpret_cast<uint64_t>(r.pQueryBlock));
        r.pPreviousBlock = resolve_qblock(reinterpret_cast<uint64_t>(r.pPreviousBlock));
    }
    M.pLodBlocks = v.blocks.data();
    if (u64(0x50)) M.pNearViewBits = &v.near;
    if (!o.model.pSphere) throw Missing{"the model sphere"};
    std::memcpy(v.sphere.data(), o.model.pSphere, 16);
    M.pSphere = v.sphere.data();

    if (const uint64_t SA = u64(0x88)) {
        bool slots = false;
        uint64_t vf0 = 0, vf1 = 0;
        for (const GuestObjects::Range* r : go.records(GuestTag::kLodOwner)) {
            uint64_t w[3];
            if (r->bytes.size() < sizeof w) continue;
            std::memcpy(w, r->bytes.data(), sizeof w);
            if (w[0] == SA) vf0 = w[1], vf1 = w[2], slots = true;
        }
        if (!slots) throw Missing{"the LOD owner's vtable slots (tag 10's record)"};
        HostLodOwner& S = v.S;
        S.lod0 = vf0, S.lod1 = vf1;
        const uint64_t d50 = need<uint64_t>(go, SA + 0xd50, "the LOD owner's +0xd50..+0xe40");
        const uint64_t N = d50 ? need<uint64_t>(go, d50 + 0x150, "the LOD owner's parameter objects [S+0xd50]+0x150") : 0;
        if (N) {
            agl::utl::ParameterNode& n = v.node;
            if (!go.read(N, &n, sizeof(n))) throw Missing{"the ModelLodParam node (0x60 bytes)"};
            n.pParentLink = nullptr;
            if (n.hasParent) throw Unreached{"the ModelLodParam node's parent walk"};
            v.sp.pModelLodParam = &n;
        }
        if (d50) S.pParams = &v.sp;
        S.distanceOffset = need<float>(go, SA + 0xd84, "the LOD owner's +0xd50..+0xe40");
        S.fovy = need<float>(go, SA + 0xd88, "the LOD owner's +0xd50..+0xe40");
        S.distanceLimit = need<float>(go, SA + 0xd8c, "the LOD owner's +0xd50..+0xe40");
        S.startScale = need<float>(go, SA + 0xd90, "the LOD owner's +0xd50..+0xe40");
        S.renderFlags = need<uint64_t>(go, SA + 0xe20, "the LOD owner's +0xd50..+0xe40");
        S.lodFlags = need<uint32_t>(go, SA + 0xe30, "the LOD owner's +0xd50..+0xe40");
        S.forcedMaxKinds = need<uint8_t>(go, SA + 0xe36, "the LOD owner's +0xd50..+0xe40");
        S.screenHeight = need<float>(go, SA + 0x1510, "the LOD owner's +0x1510..+0x1528");
        S.screenScale = need<float>(go, SA + 0x1514, "the LOD owner's +0x1510..+0x1528");
        for (int i = 0; i < 4; i++) S.kindSizeFactor[i] = need<float>(go, SA + 0x1518 + 4 * i, "the LOD owner's +0x1510..+0x1528");
        M.pLodOwner = &S;
    }

    if (const uint64_t U = u64(0x78)) {
        const uint64_t QA = need<uint64_t>(go, U + 0x18, "the unit's parameters [m+0x78] (+0x18)");
        if (QA) {
            lod_params(go, QA, v.Q, "the unit's LOD parameters [[m+0x78]+0x18] (0x90 bytes)");
            v.up.pInfo = &v.Q;
        }
        v.unit.pParams = &v.up;
        M.pUnit = &v.unit;
    }

    const size_t ns = o.shape_ptrs.size();
    v.items.resize(ns);
    const uint64_t items = u64(0x158);
    for (size_t i = 0; i < ns; i++) {
        const uint64_t SI = need<uint64_t>(go, items + 8 * i, "the shape item pointers [m+0x158] (tag 11)");
        if (!SI) throw Unreached{"a null shape item as a query object"};
        v.items[i].passedViews = need<uint32_t>(go, SI + 0x24, "a shape item (tag 12)");
        v.items[i].passedViewsSecond = need<uint32_t>(go, SI + 0x28, "a shape item (tag 12)");
    }

    gsys::CullCalc& K = v.k;
    K.pSelf = &K;
    K.readbackCount = need<uint32_t>(go, ctx + 0x130, "the context +0x130 (tag 17)");
    const uint64_t RB = need<uint64_t>(go, ctx + 0x138, "the context +0x138 (tag 17)");
    v.rb.resize(std::max<uint32_t>(K.readbackCount, 1));
    for (const gsys::ModelView& w : v.views) {
        const uint32_t ri = K.readbackCount > w.viewIndex ? w.viewIndex : 0;
        const uint64_t R = RB + 0x5548ull * ri;
        gsys::ReadbackRecord& r = v.rb[ri];
        r.flags = need<uint16_t>(go, R + 0x54dc, "a read-back record +0x54d0 (tag 18)");
        if (ri == 0) g_view0_word = r.flags, g_view0_word_set = true;
        r.queueIndex = need<uint8_t>(go, R + 0x54e1, "a read-back record +0x54d0 (tag 18)");
        if ((gsys::kReadbackRequested & ~(uint32_t)r.flags) == 0) {
            const uint64_t qa = need<uint64_t>(go, R + 0x54e8, "a read-back record +0x54d0 (tag 18)") + 0x18ull * r.queueIndex;
            v.rq.resize(r.queueIndex + 1u);
            gsys::ReadbackQueue& q = v.rq[r.queueIndex];
            if (!go.read(qa, &q.capacity, 4) || !go.read(qa + 0x10, &q.counter, 4)) q.capacity = 1u << 16, q.counter = 0;
            q.pEntries = v.rq_entries.emplace_back(std::min<uint32_t>(q.capacity, 1u << 16)).data();
            if (q.capacity > (1u << 16)) throw Unreached{"a read-back queue over 65536 entries"};
            r.pQueues = &v.rq.front();
        }
    }
    K.pReadback = v.rb.data();

    if (index & 8) {
        K.cascades.setCount = need<uint32_t>(go, ctx + 0xae0 + 0x278, "the context +0xae0 (tag 17)");
        for (int i = 0; i < 32; i++) v.skip[i] = need<float>(go, ctx + 0xae0 + 0x2a8 + 4 * i, "the context +0xae0 (tag 17)");
        K.cascades.pSkipLimits = v.skip.data();
        const SceneInputs::SunShadowRecord* sr = scene.sun_shadow_record();
        if (sr)
            for (int32_t k = 0; k < sr->cascade_count && k < 16; k++) v.skip[2 * k] = sr->skip_limit[k];
        for (const gsys::ModelView& w : v.views)
            if (K.cascades.setCount > w.viewIndex && w.viewIndex != 0) throw Missing{"the cascade set of a view other than 0"};
        if (sr) {
            gsys::ModelCascadeSet& C = v.cset;
            C.boxFn = sr->box_fn, C.boxAdjust = sr->box_adj, C.sphereFn = sr->sphere_fn, C.sphereAdjust = sr->sphere_adj;
            if ((sr->box_adj >> 1) || (sr->sphere_adj >> 1)) throw Unreached{"a cascade test member pointer with a this adjustment"};
            C.cascadeCount = sr->cascade_count;
            v.cplanes.resize(sr->records.size());
            for (size_t c = 0; c < sr->records.size(); c++) {
                v.cplanes[c].planeCount = sr->records[c].plane_count;
                std::memcpy(v.cplanes[c].planes, sr->records[c].planes, sizeof v.cplanes[c].planes);
            }
            C.planesCount = (uint32_t)std::min<size_t>(sr->planes_count, v.cplanes.size());
            C.pCascadePlanes = v.cplanes.data();
            K.cascades.pSets = &C;
            K.cascades.defaultSphereFn = sr->sphere_resolved;
            K.cascades.defaultBoxFn = sr->box_resolved;
        } else if ((index & 8) && !(index & 32)) {
            throw Missing{"the cascade set (SceneInputs::sun_shadow_record)"};
        }
    }
    if (o.model.pInstanceSet) build_instances(go, m, mb, o, nvi, v);
    v.recs.resize(count + 1u);
}

struct HostQuery {
    static constexpr uint64_t kPoolSlot = 0x84ea2cc8, kFrameSlot = 0x84ca6db8;
    gsys::QueryPool pool{};
    std::vector<gsys::QueryBlock> ring;
    std::vector<uint8_t> flags;
    std::vector<uint8_t> reports;
    agl::detail::MemoryPool memory{};
    uint32_t live = 0;
    gsys::QueryAllocGlobals alloc{};
    uint64_t ring_address = 0;
    std::string missing;

    void build(const GuestObjects& go, gsys::QueryGlobals& g) {
        uint64_t PA = 0;
        const uint64_t pool_slot = image_address(go, kPoolSlot), frame_slot = image_address(go, kFrameSlot);
        if (!pool_slot || !frame_slot) {
            missing = "the image record (tag 52: the image globals' host addresses)";
            return;
        }
        gsys::QueryPool& P = pool;
        if (!go.read(pool_slot, &PA, 8) || !PA || !go.read(PA, &P, sizeof(P))) {
            missing = "the query pool [g_84ea2cc8] (0x140 bytes, at the present's first call)";
            return;
        }
        uint64_t f1 = 0, f2 = 0;
        if (!go.read(frame_slot, &f1, 8) || !f1 || !go.read(f1, &f2, 8) || !f2 || !go.read(f2 + 0xc, &alloc.frame, 4)) {
            missing = "the frame word w[[[g_84ca6db8]]+0xc]";
            return;
        }
        const uint64_t fa = reinterpret_cast<uint64_t>(P.pFlags);
        const uint64_t ra = reinterpret_cast<uint64_t>(P.pBlocks);
        if (P.blockCount > (1u << 16) || P.flagCapacity > (1u << 20) || P.capacity > (1u << 20)) {
            missing = "a query pool larger than the adapter's limits";
            return;
        }
        flags.assign(P.flagCapacity, 0);
        if (fa) go.read(fa, flags.data(), flags.size());
        P.pFlags = fa ? flags.data() : nullptr;
        reports.assign((size_t)P.capacity * 0x20 + 0x60, 0);
        // (agl keeps the pool's and the block's fields private: the CPU address to the pool's +0x100, the block's
        // memory (+0x08, the pool's start: offset 0) and pool (+0x10) as bytes)
        uint8_t* const cpu = reports.data();
        const agl::detail::MemoryPool* const pool_object = &memory;
        const uint64_t no_memory = 0;
        std::memcpy(reinterpret_cast<uint8_t*>(&memory) + 0x100, &cpu, sizeof cpu);
        std::memcpy(reinterpret_cast<uint8_t*>(&P.reportMemory) + 0x08, &no_memory, sizeof no_memory);
        std::memcpy(reinterpret_cast<uint8_t*>(&P.reportMemory) + 0x10, &pool_object, sizeof pool_object);
        ring.assign(P.blockCount, gsys::QueryBlock{});
        ring_address = ra;
        for (uint32_t i = 0; i < P.blockCount; i++) {
            gsys::QueryBlock& B = ring[i];
            if (ra) go.read(ra + 0x80ull * i, &B, sizeof(B));
            const uint64_t sf = reinterpret_cast<uint64_t>(B.pSlotFlags);
            B.pReportMemory = &P.reportMemory, B.pMemory = &memory;
            B.pSlotFlags = fa && sf >= fa && sf < fa + flags.size() ? flags.data() + (sf - fa) : nullptr;
            if (B.reportOffset + (uint64_t)B.reportBytes > reports.size()) B.reportOffset = 0;
        }
        P.pBlocks = ring.data();
        alloc.pLiveBuffers = &live;
        g.frame = alloc.frame, g.pPool = &P, g.pAlloc = &alloc;
    }
};

struct Tally2 {
    size_t run = 0, one_call = 0, checked = 0, equal = 0, member_same = 0, member_differ = 0, logged = 0;
    std::map<std::string, int> left;
};

// ---- Region E1: Env cube faces (gsys::CullCpuShapesCubeFaces) ---------------

struct CubeSetHost {
    uint64_t M = 0;
    gsys::ModelCubeFaceSet set{};
    std::deque<gsys::CubeFaceCamera> cams;
    std::vector<const gsys::CubeFaceCamera*> cam_ptrs;
    int32_t counter = 0;
    gsys::ModelCubeRecordBuffer buf{};
    std::vector<gsys::ModelCubeShadowRecord> recs;
    gsys::ModelCubeKeyList lists[2]{};
    std::vector<gsys::ModelCubeShadowRecord*> entries[2];
    uint64_t list_guest[2] = {};
    gsys::CubeCaptureState state{};
    gsys::CubeCaptureContext ctx{};
};

struct HostCubeQueryObject final : gsys::ModelQueryObject {
    uint64_t gate_fn = 0;
    uint64_t gate_one = 0;
    uint32_t Gate() const override {
        if (gate_fn == gate_one) return 1;
        if (gate_fn == 0x8366cb30ull) return 0;
        throw Unreached{"query_object_gate (the model's query object, region E1)"};
    }
    void AdjustCube(gsys::ModelCubeQuery&) const override {
        throw Unreached{"query_object_adjust (the model's query object, region E1)"};
    }
};

struct HostCubeShape final : gsys::ModelCubeShape {
    uint64_t key_fn = 0, key_fn_default = 0;   // the guest item's vfunc +0x60 and the image's default
    int32_t GetKey() const override {
        if (key_fn != key_fn_default) throw Unreached{"the shape's vfunc +0x60 (region E1)"};
        return gsys::ModelCubeShape::GetKey();
    }
};

struct HostCubeModel final : gsys::ModelCubeModel {
    const std::vector<const gsys::ModelCubeShape*>* shape_ptrs = nullptr;
    uint64_t shape_at = 0, default_shape_at = 0;
    uint64_t cube_cull = 0;
    static constexpr uint64_t kDefaultCubeCull = 0x8366c1d0ull;   // the image's model cube cull
    const gsys::ModelCubeShape* GetShapeAt(uint16_t idx) const override {
        if (shape_at != default_shape_at) throw Unreached{"the model's vfunc +0x1f0 (region E1)"};
        return shape_ptrs && idx < shape_ptrs->size() ? (*shape_ptrs)[idx] : nullptr;
    }
    uint32_t CullCubeFaces(gsys::ModelCubeFaceSet& set, bool box) override {
        if (cube_cull != kDefaultCubeCull) throw Unreached{"the model's vfunc +0x258 (its own cube cull, region E1)"};
        return gsys::ModelCubeModel::CullCubeFaces(set, box);
    }
};

struct CubeModelHost {
    HostCubeModel model{};
    HostCubeQueryObject qobj{};
    gsys::ModelCubeModelParams params{};
    std::vector<gsys::MaterialSetEntry> mats;
    std::vector<uint16_t> indices;
    gsys::CubeInstanceSetBounds iset{};
    std::array<float, 4> sphere{};
    std::deque<HostCubeShape> shapes;
    std::vector<const gsys::ModelCubeShape*> shape_ptrs;
};

std::unique_ptr<CubeSetHost> g_cube;
std::string g_cube_why;
std::deque<std::unique_ptr<CubeModelHost>> g_cube_models;
std::map<const gsys::ModelCubeShape*, uint64_t> g_cube_shape_si;
struct CubeTally {
    size_t run = 0, with_records = 0;
    std::map<std::string, int> left;
} g_cube_tally;
std::map<uint64_t, std::vector<gsys::ShapeListRecord>> g_cube_queue_records;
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
        c->ctx.pState = &c->state;
        if (!M) {
            g_cube = std::move(c);
            return;
        }
        c->M = M;
        gsys::ModelCubeFaceSet& s = c->set;
        rd(M + 0xf18, &s.faceCount, 4, "the cube manager M (tag 86)"), rd(M + 0xf1c, &s.lodLimit, 4, "the cube manager M (tag 86)");
        if (s.faceCount > 64) throw Unreached{"more than 64 cube faces"};
        c->cam_ptrs.resize((size_t)std::max<int32_t>(s.faceCount, 0));
        for (int32_t k = 0; k < s.faceCount; k++) {
            uint64_t ca = 0;
            rd(M + 0xf20 + 8ull * k, &ca, 8, "the cube manager M (tag 86)");
            gsys::CubeFaceCamera& fc = c->cams.emplace_back();
            const char* cw = "a cube face camera [M+0xf20+8k] 0x268 (tag 86)";
            rd(ca + 0x8, fc.sidePlanes, 0x40, cw), rd(ca + 0x108, &fc.view44, 0x40, cw);
            rd(ca + 0x1c8, &fc.nearZ, 4, cw), rd(ca + 0x1cc, &fc.farZ, 4, cw);
            rd(ca + 0x1f0, fc.worldPlanes, sizeof fc.worldPlanes, cw), rd(ca + 0x250, &fc.worldBox, sizeof fc.worldBox, cw);
            c->cam_ptrs[(size_t)k] = &fc;
        }
        s.ppFaceCameras = c->cam_ptrs.data();
        uint64_t B = 0;
        rd(M + 0xf18 + 0x210, &B, 8, "the cube manager M (tag 86)");
        rd(B + 8, &c->buf.capacity, 4, "the cube record buffer (tag 86)");
        c->recs.resize((size_t)std::max<int32_t>(c->buf.capacity, 1));
        c->buf.pRecords = c->recs.data();
        s.pRecordCounter = &c->counter, s.pRecordBuffer = &c->buf;
        for (int k = 0; k < 2; k++) {
            rd(M + 0xf18 + 0x218 + 8ull * k, &c->list_guest[k], 8, "the cube manager M (tag 86)");
            c->entries[k].resize(c->recs.size());
            c->lists[k].ppEntries = c->entries[k].data();
            s.pKeyLists[k] = &c->lists[k];
        }
        c->ctx.pFaceSet = &c->set;
        g_cube = std::move(c);
    } catch (const Missing& e) {
        g_cube_why = "not handed over: " + e.what;
    } catch (const Unreached& e) {
        g_cube_why = std::string("not adapted: ") + e.hook;
    }
}

void e1_run(const GuestObjects& go, uint64_t m, const CallObjects& o, const ModelClass& cls, uint32_t views_result,
            const std::map<uint64_t, ItemClass>& classes, const ItemDefaults& e2g) {
    if (!g_cube) {
        g_cube_tally.left[g_cube_why.empty() ? std::string("no face set") : g_cube_why]++;
        return;
    }
    auto h = std::make_unique<CubeModelHost>();
    try {
        std::array<uint8_t, 0x300> mb{};
        if (!go.read(m, mb.data(), mb.size())) throw Missing{"the model (tag 2)"};
        auto u64 = [&](size_t off) { uint64_t x; std::memcpy(&x, &mb[off], 8); return x; };
        gsys::ModelCubeModel& M = h->model;
        if (!cls.has_cube_cull) throw Missing{"the model's vfunc +0x258 (record tag 49, word 19)"};
        h->model.shape_at = cls.slot[4], h->model.cube_cull = cls.cube_cull;
        std::memcpy(&M.queryFlags, &mb[0x12], 2), M.lodCount = mb[0x17], std::memcpy(&M.shapeCount, &mb[0x24], 2);
        h->indices.resize(M.shapeCount);
        for (uint32_t k = 0; k < M.shapeCount; k++) h->indices[k] = need<uint16_t>(go, u64(0x30) + 2ull * k, "the shape indices [m+0x30] (tag 55)");
        M.pShapeIndices = h->indices.data();
        const uint64_t P = u64(0x38);
        std::array<uint8_t, 0x40> pb{};
        if (!go.read(P, pb.data(), pb.size())) throw Missing{"the pass bits [m+0x38] (tag 3)"};
        uint64_t ma;
        std::memcpy(&ma, &pb[8], 8), std::memcpy(&h->params.cubeLists, &pb[0x18], 4), M.paramFlags = pb[0x24];
        const size_t nm = o.mats.size();
        h->mats.resize(std::max<size_t>(nm, 1));
        if (nm && !go.read(ma, h->mats.data(), nm * sizeof(gsys::MaterialSetEntry))) throw Missing{"the materials [P+8] (tag 19)"};
        h->params.pMaterials = h->mats.data();
        M.pParams = &h->params;
        if (const uint64_t X = u64(0x48)) {
            if (!go.read(X + 0x74, &h->iset.bounds, sizeof(h->iset.bounds))) throw Missing{"the instance set [m+0x48] (tag 5)"};
            M.pInstanceSet = &h->iset;
        }
        const uint64_t SP = u64(0x60);
        if (SP == m + 0x68) std::memcpy(h->sphere.data(), &mb[0x68], 16);
        else if (!SP || !go.read(SP, h->sphere.data(), 16)) throw Missing{"the model sphere [m+0x60] (tag 9)"};
        M.pSphere = h->sphere.data();
        h->qobj.gate_fn = cls.sink[1];
        h->qobj.gate_one = cls.def[4];
        M.pQueryObject = &h->qobj;
        h->model.shape_ptrs = &h->shape_ptrs;
        h->model.default_shape_at = cls.def[2];
        uint16_t max_idx = 0;
        for (uint16_t ix : h->indices) max_idx = std::max(max_idx, ix);
        h->shape_ptrs.assign(M.shapeCount ? max_idx + 1u : 0u, nullptr);
        for (uint16_t ix : h->indices) {
            if (h->shape_ptrs[ix]) continue;
            const uint64_t SI = need<uint64_t>(go, u64(0x158) + 8ull * ix, "the shape item pointers [m+0x158] (tag 11)");
            std::array<uint8_t, 0x90> b{};
            if (!SI || !go.read(SI, b.data(), b.size())) throw Missing{"a shape item (tag 12)"};
            uint64_t vt, sl;
            std::memcpy(&vt, &b[0], 8), std::memcpy(&sl, &b[0x68], 8);
            const auto ic = classes.find(vt);
            if (ic == classes.end()) throw Missing{"a shape item's class slots (record tag 53)"};
            HostCubeShape& s = h->shapes.emplace_back();
            s.key_fn = ic->second.passWord, s.key_fn_default = e2g.passWord;
            s.pModel = &h->model;
            uint16_t mat_idx = 0;
            std::memcpy(&mat_idx, &b[0x1a], 2);
            s.materialIndex = mat_idx;
            std::memcpy(&s.drawFlags, &b[0x1e], 2), s.sortSubKey = b[0x20], std::memcpy(&s.sortGroup, &b[0x22], 2);
            if (sl) s.keyMiddle = need<int32_t>(go, sl + 0x1f8, "a shape item's slots [SI+0x68] (tag 21)");
            if (nm && s.materialIndex >= nm) throw Unreached{"a shape item's material index past the set's"};
            h->shape_ptrs[ix] = &s;
            g_cube_shape_si[&s] = SI;
        }
        const gsys::CubeFacesResult r = gsys::CullCpuShapesCubeFaces(M, views_result, g_cube->ctx, o.fr.viewTests);
        g_cube_tally.run++, g_cube_tally.with_records += (r.result & 1) != 0;
        g_cube_models.push_back(std::move(h));
    } catch (const Missing& e) {
        g_cube_tally.left["not handed over: " + e.what]++;
    } catch (const Unreached& e) {
        g_cube_tally.left[std::string("not adapted: ") + e.hook]++;
    }
}

void cube_queues_finish() {
    g_cube_queue_records.clear(), g_cube_queue_dropped.clear();
    if (!g_cube || !g_cube->M) return;
    std::map<uint64_t, const gsys::ShapeListItem*> item_of;
    for (const auto& [it, r] : g_item_refs) item_of[r.guest_item] = it;
    for (int k = 0; k < 2; k++) {
        std::vector<gsys::ShapeListRecord>& out = g_cube_queue_records[g_cube->list_guest[k]];
        size_t& dropped = g_cube_queue_dropped[g_cube->list_guest[k]];
        for (int32_t j = 0; j < g_cube->lists[k].count; j++) {
            const gsys::ModelCubeShadowRecord& c = *g_cube->lists[k].ppEntries[j];
            const auto si = g_cube_shape_si.find(c.pShape);
            const auto it = si != g_cube_shape_si.end() ? item_of.find(si->second) : item_of.end();
            if (it == item_of.end()) {
                dropped++;
                continue;
            }
            gsys::ShapeListRecord& x = out.emplace_back();
            x.sortKey = c.key, x.mask = c.faceMask, x.subIndex = c.unk0c, x.state = c.lodMaterial;
            x.pItem = it->second;
        }
    }
}

void b2_run(const GuestObjects& go, const SceneInputs& scene, uint64_t m, uint64_t views, uint32_t count, uint64_t ctx,
            uint32_t arena, uint32_t ix, CallObjects& o, const ViewOccluder* occ, const gsys::ViewsGlobals& vg,
            const std::map<uint64_t, uint32_t>& inst_of, const std::vector<Instance>& instances, bool one_call, HostQuery& hq, Tally2& t,
            const std::map<uint64_t, ItemClass>& item_classes, const ItemDefaults* e2g, Tally3& t3,
            const gsys::BlocksGlobals* bg, Tally3& tg, const ModelClass& cls) {
    std::shared_ptr<ViewsObjects> v = std::make_shared<ViewsObjects>();
    g_views_current = v;
    v->vg = &vg;
    v->cg = g_instance_globals;
    v->ventries.resize(4096);
    v->arena.resize(64);
    v->arena_globals.pSlots = v->arena.data(), v->arena_globals.coreTlsSlot = 0;
    v->cg.pArenaCursor = v->ventries.data(), v->cg.pArena = &v->arena_globals;
    uint32_t result = 0;
    try {
        if (o.model.pInstanceSet && !g_instance_globals_ok) throw Missing{"the instance cull's system words (tag 52)"};
        if (o.model.pInstanceSet && o.set.liveEnd > v->ventries.size()) throw Unreached{"an instance set over 4096 instances"};
        v->ring = hq.ring.data(), v->ring_address = hq.ring_address, v->ring_count = (uint32_t)hq.ring.size();
        build_views(go, scene, m, views, count, ctx, ix, o, occ, *v);
        if ((ix & 3) && !hq.missing.empty()) throw Missing{hq.missing};
        result = gsys::CallModelViews(ix, v->vm, v->views.data(), (int32_t)count, v->recs.data(), &v->k, o.fr.viewMask,
                                      o.fr.flags, (int32_t)arena, vg);
    } catch (const Missing& e) {
        t.left["not handed over: " + e.what]++;
        return;
    } catch (const Unreached& e) {
        t.left[std::string("not adapted: ") + e.hook]++;
        return;
    }
    t.run++;
    {
        static const ItemDefaults kNone{};
        e1_run(go, m, o, cls, result, item_classes, e2g ? *e2g : kNone);
    }
    for (const InstanceHost& h : v->ihosts) {
        if (h.records.empty()) continue;
        const gsys::InstanceViewRecord& r = h.records[0];
        PortInstanceResult& x = g_port_instances[h.guest];
        x.visibility_mask = r.visibilityMask, x.lod = r.pLodSource ? *r.pLodSource : r.lod, x.view_depth = r.viewDepth;
        const auto mi = inst_of.find(m);
        x.set_model = mi != inst_of.end() ? mi->second : 0xffffffffu;
    }
    if (const auto e2i = inst_of.find(m); e2i != inst_of.end() && one_call) {
        try {
            static const ItemDefaults kNone{};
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
    if (const auto gi = inst_of.find(m); gi != inst_of.end() && one_call && (result & 1)) {
        try {
            if (!bg) throw Missing{"region G's defaults and member table (record tag 58)"};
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
    const gsys::ModelViewRecord* R = nullptr;
    for (const gsys::ModelViewRecord& r : v->recs) {
        if (!r.pView) break;
        if (r.pView->viewIndex == 0) R = &r;
    }
    if (!o.model.pInstanceSet && !inst.template_matrices) {
        PortCullResult& pr2 = g_port_results[io->second];
        pr2 = {};
        if (R) pr2.record = true, pr2.mask = R->mask, pr2.unk_14 = R->unk14, pr2.lod = R->lod, pr2.flags = R->flags;
        const size_t stride = o.mset.viewCount;
        for (size_t i = 0; i < o.shape_ptrs.size(); i++) {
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
    const uint64_t r10 = (uint64_t)R->mask | ((uint64_t)R->unk14 << 32);
    const uint32_t r18 = (uint32_t)R->unk18 | ((uint32_t)R->biasedLod << 8) | ((uint32_t)R->lod << 16) | ((uint32_t)R->flags << 24);
    uint32_t a[4] = {(uint32_t)r10, (uint32_t)(r10 >> 32), r18, 0}, e[4] = {(uint32_t)inst.vr_10, (uint32_t)(inst.vr_10 >> 32), inst.vr_18, 0};
    if (inst.cascade_mask_given) a[3] = R->mask | ((uint32_t)R->flags << 24), e[3] = inst.cascade_r10 | ((uint32_t)inst.cascade_r1b << 24);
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

gsys::ShapeListRecord* cull_port_record(uint64_t r) {
    if (const auto k = g_kept_records.find(r); k != g_kept_records.end()) return k->second;
    auto c = g_cache_records.upper_bound(r);
    if (c == g_cache_records.begin()) return nullptr;
    --c;
    const uint64_t off = r - c->first;
    if (off % 0x18 || off / 0x18 >= c->second.capacity) return nullptr;
    return c->second.host + off / 0x18;
}

const std::map<uint64_t, PortInstanceResult>& cull_port_instances() { return g_port_instances; }
const std::map<uint32_t, std::map<uint16_t, PortRuns>>& cull_port_runs() { return g_port_runs; }
const std::map<uint32_t, PortUnitBlocks>& cull_port_unit_blocks() { return g_port_units; }
const std::map<uint32_t, std::vector<PortSetDraw>>& cull_port_set_draws() { return g_set_draws; }
bool cull_port_view0_word(uint16_t& out) {
    out = g_view0_word;
    return g_view0_word_set;
}

void cull_shapes_port_clear() {
    g_port_results.clear(), g_port_lists.clear(), g_port_instances.clear(), g_port_runs.clear(), g_port_units.clear();
    g_list_objects.clear(), g_kept_records.clear(), g_cache_records.clear(), g_item_refs.clear(), g_main_occluder = 0;
    g_set_draws.clear(), g_set_drawers.clear(), g_views_current.reset();
    g_view0_word_set = false;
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
    const ViewOccluder* occ = scene.engine_occluder();

    gsys::ViewsGlobals vg{};
    vg.lod.loaderTlsLow = 1, vg.lod.loaderTlsHigh = 0;
    HostQuery hq;
    hq.build(go, vg.query);
    instance_globals(go, vg.query.frame);

    std::map<uint64_t, int> calls_of;
    for (const GuestObjects::Range* r : go.records(GuestTag::kCcsCall))
        if (r->bytes.size() >= 8) {
            uint64_t m;
            std::memcpy(&m, &r->bytes[0], 8);
            calls_of[m]++;
        }
    Tally2 t2;
    Tally3 t3, tg;
    gsys::BlocksGlobals bg{};
    const bool bg_ok = g_blocks_globals(go, vg.query.frame, bg);
    std::map<uint64_t, ItemClass> item_classes;
    ItemDefaults e2g{};
    const bool e2g_ok = e2_classes(go, item_classes, e2g);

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
    std::map<uint64_t, bool> seen;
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
            if (go.read(m + 0x38, &P, 8) && P && go.read(P + 0x21, &f, 1) && (f & gsys::ShapePassFlag::kRebuild)) t.rebuild_set++;
        }
        const auto cl = classes.find(m);
        if (cl == classes.end()) {
            t.left["no model class record (tag 49)"]++;
            continue;
        }
        auto o = std::make_unique<CallObjects>();
        PassBuild pb{};
        bool rebuilt = false;
        uint32_t ix = 0;
        try {
            build(go, m, views, ctx, cl->second, *o);
            pb.set = &o->mset, pb.unit = &o->unit, pb.bits = &o->bits;
            o->model.pb = &pb;
            ix = gsys::PrepareCpuShapes(o->model, flags, &o->view, count, o->ctx, arena, o->g, o->fr);
            t.index[(ix << 8) | (count & 0xff) | (o->model.pInstanceSet ? 0x10000u : 0u)]++;
            rebuilt = pb.ran;
        } catch (const Missing& e) {
            t.left["not handed over: " + e.what]++;
            continue;
        } catch (const Unreached& e) {
            t.left[std::string("not adapted: ") + e.hook]++;
            continue;
        }
        t.run++, t.rebuilt += rebuilt;
        b2_run(go, scene, m, views, count, ctx, arena, ix, *o, occ, vg, inst_of, instances, calls_of[m] == 1, hq, t2,
               item_classes, e2g_ok ? &e2g : nullptr, t3, bg_ok ? &bg : nullptr, tg, cl->second);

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
    for (const auto& [k, c] : t.index) w += std::to_string(c) + " x entry " + std::to_string((k >> 8) & 0xff) + " (" + std::to_string(k & 0xff) + " views" + (k >> 16 ? ", instance set" : "") + "); ";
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
                     g_cube_tally.with_records, g_cube && g_cube->M ? g_cube->set.faceCount : 0, q.c_str());
        std::string lw;
        for (const auto& [k, c] : g_cube_tally.left) lw += std::to_string(c) + " " + k + "; ";
        if (!lw.empty()) std::fprintf(stderr, "hr: cull env cube faces port: left out: %s\n", lw.c_str());
    }
    w.clear();
    for (const auto& [k, c] : t3.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: cull shape lists port: left out: %s\n", w.c_str());
    std::fprintf(stderr, "hr: cull unit blocks (region G) on the port at present %lld: %zu models run, %zu with blocks written; "
                 "materials: %zu built, %zu copies written, %zu not handed over\n", go.present, tg.run,
                 g_port_units.size(), g_material_stats.built, g_material_stats.written, g_material_stats.missing);
    w.clear();
    for (const auto& [k, c] : g_material_stats.why) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: cull unit blocks port: materials not handed over: %s\n", w.c_str());
    g_material_stats = {};
    w.clear();
    for (const auto& [k, c] : tg.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: cull unit blocks port: left out: %s\n", w.c_str());
    std::fprintf(stderr, "hr: instanced drawer (DrawOcclusionGated) at present %lld: %zu set models, %zu calls, %zu instance draws "
                 "(%zu records by layer, %zu of another pass)\n",
                 go.present, g_drawer_tally.models, g_drawer_tally.calls, g_drawer_tally.drawn, g_drawer_tally.records, g_drawer_tally.other_pass);
    w.clear();
    for (const auto& [k, c] : g_drawer_tally.left) w += std::to_string(c) + " " + k + "; ";
    if (!w.empty()) std::fprintf(stderr, "hr: instanced drawer port: left out: %s\n", w.c_str());
}

bool cull_port_item(const gsys::ShapeListItem* item, PortItemObjects& out) {
    const auto r = g_item_refs.find(item);
    if (r == g_item_refs.end()) return false;
    out.guest_item = r->second.guest_item, out.guest_model = r->second.guest_model;
    out.inst = r->second.inst, out.view_count = r->second.view_count;
    out.entries = r->second.lists->entries.data(), out.entry_count = (uint32_t)r->second.lists->entries.size();
    return true;
}

uint64_t cull_port_main_occluder() { return g_main_occluder; }

const std::vector<gsys::ShapeListRecord>* cull_port_cube_queue(uint64_t guest_queue) {
    const auto it = g_cube_queue_records.find(guest_queue);
    return it == g_cube_queue_records.end() ? nullptr : &it->second;
}

bool cull_port_set_draw(uint64_t guest_model, uint64_t guest_item, gsys::JobDrawContext& ctx, uint32_t lod, uint32_t draw_flags,
                        const uint8_t* view, std::map<uint64_t, int>& drawn, std::string& why) {
    const auto it = g_set_drawers.find(guest_model);
    if (it == g_set_drawers.end()) return why = "the set model's drawer not built (set_draws_run left it out)", false;
    SetDrawer& sd = *it->second;
    DrawerRecorder& d = sd.d;
    if (g_drawer_table.empty()) return why = "the drawer table (record tag 61)", false;
    try {
        SetDrawer::ItemHost& ih = sd.item_of(guest_item);
        const uint8_t* cb = view + 0x60;
        std::memcpy(d.camera.sidePlanes, cb + 0x08, 0x40), std::memcpy(&d.camera.view44, cb + 0x108, 0x40);
        std::memcpy(&d.camera.nearZ, cb + 0x1c8, 4), std::memcpy(&d.camera.farZ, cb + 0x1cc, 4);
        d.camera_view = ctx.viewIndex;
        d.out = &drawn, d.have_current = false;
        d.lists = ih.lists.data(), d.list_count = (uint32_t)ih.lists.size();
        HostInstRenderPass rp{};
        if (ctx.pPass) {
            rp.viewSlot = ctx.pPass->viewSlot;
            rp.unk09 = ctx.pPass->unk09;
            rp.queueFlags = ctx.pPass->queueFlags;
            rp.mainViewIndex = ctx.pPass->mainViewIndex;
            rp.flags = ctx.pPass->flags;
            rp.firstView = ctx.pPass->firstView;
            rp.viewCount = ctx.pPass->viewCount;
            rp.pViews = ctx.pPass->pViews;
            rp.lineWidth = ctx.pPass->lineWidth;
            rp.pointSize = ctx.pPass->pointSize;
        }
        rp.rec = &d;
        InstCmdBackend backend{};
        backend.rec = &d;
        nn::gfx::CommandBuffer cmd{};
        cmd.SetBackend(&backend);
        agl::JobHolder holder{};
        holder.commandBuffer = cmd;
        const gsys::JobRenderPass* prev_pass = ctx.pPass;
        agl::JobHolder* prev_job = ctx.pJob;
        struct Restore {
            gsys::JobDrawContext& c;
            const gsys::JobRenderPass* p;
            agl::JobHolder* j;
            ~Restore() { c.pPass = p, c.pJob = j; }
        } restore{ctx, prev_pass, prev_job};
        ctx.pPass = &rp;
        ctx.pJob = &holder;
        gsys::DrawOcclusionGated(ih.si, ctx, lod, draw_flags, g_drawer_table.data());
        return true;
    } catch (const Missing& e) {
        why = "not handed over: " + e.what;
    } catch (const Unreached& e) {
        why = std::string("not adapted: ") + e.hook;
    }
    return false;
}

}  // namespace hr
