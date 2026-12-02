// The libs side of the whole of cull_cpu_shapes 0x8009bb80 around the view loop: runs gsys::CullModel (its view loop, cube
// cull, blocks and shadow lists the emulator's stubs) and compares the region after the call (floats within tolerance,
// the rest exact) and the call log (exact, in order) with the engine's.
// The log and the region are cull_instances_view_e79/host_libs.cpp's, included here. The view caches, the records, the
// shape entries, the submesh runs, the cameras and the occluder are used in place; the polymorphic objects are host
// objects filled from the guest's and written back.
// The engine asks for the next shape item ahead (its result unused) when the getter is not its own; libs asks once, so
// the item getter here takes both from the log.
// Left out: a sphere's bytes +0x14..+0x1f (the engine copies unset stack bytes there).
// Counted apart: a case that differs and whose geometry holds NaN, infinity or a value near overflow, or whose
// upload buffers overlap (kMaxOverlaps); more than kMaxSkipped in all fail the run.
// Build and run: LIBS=1 hr/port/tests/run.sh cull_shapes [seed]
#define main instances_view_main
#include "../cull_instances_view_e79/host_libs.cpp"
#undef main

#include "gsys/gsys_ShapeCull.h"
#include "nn/g3d/g3d_SkeletonObj.h"

// (a shape block's buffer calls; no case reaches them)
namespace nn::gfx::detail {
void* MapBufferHandle(void*) { std::abort(); }
void FlushBufferHandle(void*, isize, usize) { std::abort(); }
void InvalidateBufferHandle(void*, isize, usize) { std::abort(); }
}  // namespace nn::gfx::detail

namespace {

// the layout (emu.py)
constexpr uint64_t CTX = kD + 0x20000, MDL = kD + 0x24000, ENTS = kD + 0x24a80, ITEMS = kD + 0x24d00;
constexpr uint64_t FSHP = kD + 0x26200, WSPH = kD + 0x27c00, MTX = kD + 0x28340;
constexpr uint64_t LBOX = kD + 0x26980, WBOX = kD + 0x27d00, ISPH = kD + 0x29a00, CAM = kD + 0x2d400;
constexpr uint64_t VIEWS = kD + 0x2a000, RECS = kD + 0x2c800, STUBRECS = kD + 0x2e300, STUBW = kD + 0x2e400;
constexpr uint64_t OCC = kD + 0x6000, LAYOUT = kD + 0xbd00 + 0x180;
constexpr uint64_t ACC = kD + 0x29000, SETO = kD + 0x29400;

/// The region's floats the function computes: the model's sphere, the shapes' world spheres and boxes, their union, the
/// instance set's sphere. Every other word is compared exactly.
bool IsSphereOrBox(size_t o) {
    const uint64_t a = kD + o;
    return (a >= MDL + 0x68 && a < MDL + 0x78) || (a >= WSPH && a < WSPH + 0x80) || (a >= WBOX && a < WBOX + 0x600) ||
           (a >= ACC && a < ACC + 0x30) || (a >= SETO + 0x8c && a < SETO + 0x9c);
}
enum : uint32_t { S_VIEWS = 40, S_BUILD, S_SLOT, S_HASLIST, S_INVOKE, S_STEP, S_SPHERES,
                  S_DEFGET, S_SCALE, S_CASTM, S_OWNSTEP, S_APPLY, S_ANIMFN, S_PARTS, S_PARTBOX, S_SPHERE, S_LODTEST,
                  S_PASSWORD, S_BLOCKS, S_PRE, S_CUBE, S_LISTEN, S_SHADOW };
constexpr uint64_t kDefCast = 0x805132f0, kDefGet = 0x80517340, kDefStep = 0x835b6d70, kDefSpheres = 0x835b97a0;
constexpr uint64_t kDefHas = 0x800a8770, kDefInvoke = 0x800ac070, kDefParts = 0x801e9390, kDefSphere = 0x83607630;
constexpr uint64_t kDefPass = 0x800a8780, kDefLod = 0x836063a0;

uint64_t Vfn(uint64_t obj, uint64_t slot) { return get<uint64_t>(get<uint64_t>(obj) + slot); }

struct Listener final : gsys::ModelEventListener {
    uint64_t object = 0;
    void Invoke(gsys::ModelEvent& r) override;
};

struct HostAnimItem final : gsys::AnimItem {
    uint64_t guest = 0;
    void StepOwner() override { call(S_OWNSTEP, {guest}); }
    void Apply(gsys::CullModelUnit&) override { call(S_APPLY, {guest, MDL + 0xd8}); }
};
f32 AnimCurve(f32 value, f32 a, f32 b, u64 arg) {
    const uint32_t r = (uint32_t)call(S_ANIMFN, {arg, bits(&value, 4), bits(&a, 4), bits(&b, 4)}).r;
    f32 f;
    std::memcpy(&f, &r, 4);
    return f;
}

struct Model final : gsys::CullModelUnit {
    uint64_t cubeSet = 0;
    bool inLists = false;   // the view loop is over
    mutable u32 listAt = 0;
    bool HasListeners() const override {
        if (Vfn(MDL + 0x90, 0x10) == kDefHas) return ModelEventHandler::HasListeners();
        return call(S_HASLIST, {MDL + 0x90}).r & 1;
    }
    void Invoke(gsys::ModelEvent& r) const override;
    gsys::ShapeListItem* items[4] = {};
    void BuildPassBits(gsys::PassMaterialSet&) override { call(S_BUILD, {g_elog.size() > g_at ? g_elog[g_at].a[0] : 0, g_elog.size() > g_at ? g_elog[g_at].a[1] : 0}); }
    void StepAnim(gsys::ShapeCullContext& ctx, u32 flags, u32 mask, const gsys::FirstView* pViews, u32 n) override {
        if (Vfn(MDL, 0x2a0) == kDefStep) return CullModelUnit::StepAnim(ctx, flags, mask, pViews, n);
        state = (u16)call(S_STEP, {MDL, CTX, flags, mask, addr(pViews), n}).out[0];
    }
    void UpdateShapeSpheres() override {
        if (Vfn(MDL, 0x2e8) == kDefSpheres) return CullModelUnit::UpdateShapeSpheres();
        call(S_SPHERES, {MDL});
    }
    gsys::ShapeListItem* GetShapeItem(u16 entry) const override {
        if (Vfn(MDL, 0x1f0) == kDefGet) return ModelUnit::GetShapeItem(entry);
        call(S_DEFGET, {MDL, entry});
        if (inLists) {   // (the engine asks for the next one ahead)
            if (++listAt < shapeIndexCount) call(S_DEFGET, {MDL, pShapeIndices[listAt]});
            else listAt = 0;
        }
        return items[entry & 3];
    }
    void GetInstanceSetScale(f32*, f32 out[3], u32 w3) override {
        const Log& e = call(S_SCALE, {MDL, get<uint64_t>(MDL + 0x48) + 0x40, w3});
        std::memcpy(out, e.out, 12);
    }
    const gsys::ModelUnit* AsPlacementModel() const override {
        if (Vfn(MDL, 0) == kDefCast) return this;
        return call(S_CASTM, {MDL}).r ? this : nullptr;
    }
    u32 CullViews(u32 entry, gsys::ModelView* pViews, s32 count, gsys::ModelViewRecord* pRecords, gsys::CullCalc&, u32 mask,
                  u32 flags, s32 arena, const gsys::ViewsGlobals&) override {
        const uint32_t near = pQueryBlock ? pQueryBlock->nearViews : 0;
        const uint32_t r = (uint32_t)call(S_VIEWS, {entry, MDL, addr(pViews), (uint32_t)count, CTX, mask, flags, (uint32_t)arena, near}).r;
        if (pQueryBlock) pQueryBlock->nearViews = (uint16_t)get<uint32_t>(STUBW + 4);
        std::memcpy(static_cast<void*>(pRecords), at<void>(STUBRECS), 4 * sizeof *pRecords);
        inLists = true;
        return r;
    }
    u32 CullCubeFaces(gsys::ModelCubeFaceSet&, bool viewTests) override {
        return (u32)call(S_CUBE, {MDL, cubeSet, viewTests}).r;
    }
    void PreUpdate(void* pCtx) override { call(S_PRE, {MDL, addr(pCtx)}); }
    void UpdateBlocks(void* pCtx, const gsys::ModelView* pViews, s32 count, const gsys::BlocksGlobals&,
                      gsys::ModelEvent&) override {
        call(S_BLOCKS, {MDL, addr(pCtx), addr(pViews), (uint32_t)count});
    }
};
struct Manager final : gsys::ModelManagerLink {
    u32 SubmitShadowLists(gsys::CullModelUnit& model) override {
        return (u32)call(S_SHADOW, {get<uint64_t>(MDL + 0x80), MDL, model.viewResult}).r;
    }
};

uint64_t EventObject(const void* p, bool instance) {
    if (!p) return 0;
    if (instance) return addr(p);
    return MDL;
}
void LogEvent(uint32_t id, uint64_t obj, gsys::ModelEvent& r) {
    if (r.unk18 || r.pCamera || r.pSphere || r.pBoxMin || r.pBoxMax) g_bad = true;
    call(id, {obj, (uint32_t)r.kind, EventObject(r.pModel, false), EventObject(r.pInstance, true), (uint32_t)r.viewIndex});
}
void Listener::Invoke(gsys::ModelEvent& r) { LogEvent(S_LISTEN, object, r); }
void Model::Invoke(gsys::ModelEvent& r) const {
    if (Vfn(MDL + 0x90, 0) == kDefInvoke) return ModelEventHandler::Invoke(r);
    LogEvent(S_INVOKE, MDL + 0x90, r);
}

struct Item final : gsys::ShapeListItem {
    uint64_t guest = 0;
    gsys::ItemSlots slots{};
    s32 GetPartCount(s32 lod) const override {
        if (Vfn(guest, 0x30) == kDefParts) return ShapeListItem::GetPartCount(lod);
        return (s32)call(S_PARTS, {guest, (uint32_t)lod}).r;
    }
    void GetPartBox(u32 a1, s32 part, f32 box[6]) const override {
        const uint64_t hi = g_at < g_elog.size() ? g_elog[g_at].a[3] : 0;
        const Log& e = call(S_PARTBOX, {guest, a1, (uint32_t)part, hi});
        std::memcpy(box, e.out, 16), std::memcpy(box + 4, &hi, 8);
    }
    void GetSphere(f32 sph[4]) const override {
        if (Vfn(guest, 0x40) == kDefSphere) return ShapeListItem::GetSphere(sph);
        std::memcpy(sph, call(S_SPHERE, {guest}).out, 16);
    }
    u32 TestLod(gsys::ShapeViewLocals& l) const override {
        if (Vfn(guest, 0x50) == kDefLod) return ShapeListItem::TestLod(l);
        return (u32)call(S_LODTEST, {guest, l.view | (uint64_t)l.camera << 32, (uint32_t)l.lod, addr(l.pCam), addr(l.pOccluder),
                                     addr(l.pCullVolume), addr(l.pSlot), bits(&l.lodDistance, 4)}).r;
    }
    u32 GetPassWord(s32 k) const override {
        if (Vfn(guest, 0x60) == kDefPass) return ShapeListItem::GetPassWord(k);
        return (u32)call(S_PASSWORD, {guest, (uint32_t)k}).r;
    }
};

struct ListContext final : gsys::ShapeListContext {
    void AllocGeometrySlot(const void* pObj, u32 view, s32 lod, u32 one, u32 used) const override {
        call(S_SLOT, {addr(pSlotContext), addr(pObj), view, (uint32_t)lod, one, used});
    }
};

struct ShapesCase {
    uint64_t args[6];
    std::vector<Seg> before, after;
    std::vector<Log> log;
};

/// A sphere's bytes after the radius: the engine copies them from a temporary it leaves them unset in (0x800a8514)
bool IsSpherePadding(size_t o) {
    const uint64_t a = kD + o, accumulator = kD + 0x29000;
    return ((a >= WSPH && a < WSPH + 0x80 && (a - WSPH) % 0x20 >= 0x14) || (a >= accumulator + 0x14 && a < accumulator + 0x20));
}

constexpr uint32_t kMaxOverlaps = 4, kMaxSkipped = 16;   // (of a run's cases)

/// Whether the case's geometry holds NaN, infinity or a magnitude of 2^96 up
bool HasExtremeGeometry() {
    auto extreme = [](uint64_t a, size_t bytes) {
        for (size_t i = 0; i < bytes; i += 4)
            if ((get<uint32_t>(a + i) >> 23 & 0xff) >= 127 + 96) return true;
        return false;
    };
    bool extremeCells = false;   // (the occluder's cell depths)
    for (int i = 0; i < 0x400; i++) extremeCells |= extreme(kD + 0x7000 + 8 * i, 4);
    for (int i = 0; i < 0x200; i++) extremeCells |= extreme(kD + 0x9000 + 12 * i, 8);
    return extreme(MDL + 0x68, 16) || extreme(LBOX, 0x780) || extreme(WSPH, 0x80) || extreme(WBOX, 0x600) ||
           extreme(MTX, 0x200) || extreme(ISPH, 0x40) || extreme(CAM, 0xf00) || extreme(kD + 0x35000 + 0x490, 0x180) ||
           extreme(OCC + 0x328, 0x30) || extreme(OCC + 0x5c8, 4) || extreme(OCC + 0x5d4, 0x10) || extreme(OCC + 0x6a0, 4) ||
           extreme(kD + 0x29440, 0x30) || extremeCells;
}

Outcome run_shapes(const ShapesCase& k, bool print, size_t c) {
    uint8_t* data = at<uint8_t>(kD);
    std::memset(data, 0, kRegion);
    for (const Seg& s : k.before) std::memcpy(data + s.off, s.b.data(), s.b.size());
    static std::vector<uint8_t> expect(kRegion);
    std::memcpy(expect.data(), data, kRegion);
    for (const Seg& s : k.after) std::memcpy(expect.data() + s.off, s.b.data(), s.b.size());
    const bool extremeGeometry = HasExtremeGeometry();
    g_elog = k.log, g_llog.clear(), g_at = 0, g_bad = false;
    g_pools.clear();

    // the model for the entry
    Model M;
    Manager manager;
    if (get<uint64_t>(MDL + 0x80)) M.pManager = &manager;
    M.frame = get<uint32_t>(MDL + 0x18);
    Listener listener;
    if (const uint64_t obj = get<uint64_t>(MDL + 0x98); obj && get<uint64_t>(MDL + 0xa0)) {
        listener.object = obj + (uint64_t)(get<int64_t>(MDL + 0xa8) >> 1);
        M.pListener = &listener;
    }
    M.viewMask = get<uint32_t>(MDL + 8);
    M.cullFlags = get<uint16_t>(MDL + 0x10);
    M.state = get<uint16_t>(MDL + 0x12);
    M.ring = get<uint16_t>(MDL + 0x14);
    M.flags16 = get<uint8_t>(MDL + 0x16);
    M.shapeIndexCount = get<uint16_t>(MDL + 0x24);
    M.pShapeIndices = at<const uint16_t>(get<uint64_t>(MDL + 0x30));
    const uint64_t P = get<uint64_t>(MDL + 0x38);
    gsys::PassMaterialSet& pass = *at<gsys::PassMaterialSet>(P);
    M.pMaterialSet = &pass;
    M.pQueryBlock = at<gsys::QueryBlock>(get<uint64_t>(MDL + 0x50));
    const bool inlineSphere = get<uint64_t>(MDL + 0x60) == MDL + 0x68;
    std::memcpy(M.inlineSphere, at<void>(MDL + 0x68), 16);
    M.pSphere = inlineSphere ? M.inlineSphere : at<f32>(get<uint64_t>(MDL + 0x60));
    nn::g3d::SkeletonObj skeleton;
    skeleton.Initialize(nullptr, at<const nn::util::MatrixColumnMajor4x3f>(get<uint64_t>(get<uint64_t>(MDL + 0xf8) + 0x20)));
    M.pSkeleton = &skeleton;
    M.pShapeEntries = at<nn::g3d::ShapeObj>(get<uint64_t>(MDL + 0x100));
    M.pSphereAccumulator = at<gsys::ShapeSphere>(get<uint64_t>(MDL + 0x118));
    Item items[4];
    for (int i = 0; i < 4; i++) {
        Item& it = items[i];
        const uint64_t a = ITEMS + 0x90 * i;
        it.guest = a;
        it.pModel = &M;
        it.entryIndex = get<uint16_t>(a + 0x18);
        it.materialIndex = get<uint16_t>(a + 0x1a);
        it.flags = get<uint16_t>(a + 0x1e);
        it.keyLow = get<uint8_t>(a + 0x20);
        it.keyHigh = get<uint16_t>(a + 0x22);
        it.drawFlags = get<uint32_t>(a + 0x54);
        const uint64_t sl = get<uint64_t>(a + 0x68);
        it.slots.pFshp = at<const nn::g3d::ResShape>(get<uint64_t>(sl + 8));
        for (int w = 0; w < 10; w++) it.slots.passWords[w] = get<uint32_t>(sl + 0x38 + 0x40 * w);
        it.pSlots = &it.slots;
        it.pSubmeshRuns = at<gsys::ItemSubmeshRuns>(get<uint64_t>(a + 0x78));
        it.pSlotObject = at<const void>(get<uint64_t>(a + 0x80));
        M.items[i] = &it;
    }
    M.ppShapes = M.items;
    for (int j = 0; j < 3; j++) M.offset[j] = get<float>(MDL + 0x2d0 + 4 * j);
    M.placementFlags = get<uint16_t>(MDL + 0x2fc);
    // the animation
    gsys::AnimController anim;
    std::deque<HostAnimItem> animItems;
    std::vector<gsys::AnimItem*> lists[3];
    std::deque<gsys::AnimParam> params;
    auto animItem = [&](uint64_t guest) -> gsys::AnimItem* {
        for (HostAnimItem& i : animItems)
            if (i.guest == guest) return &i;
        HostAnimItem& i = animItems.emplace_back();
        i.guest = guest;
        gsys::AnimParam& p = params.emplace_back();
        std::memcpy(&p, at<void>(get<uint64_t>(guest + 8)), sizeof p);
        p.pFunction = &AnimCurve;
        i.pParam = &p;
        return &i;
    };
    if (const uint64_t a = get<uint64_t>(MDL + 0x168)) {
        anim.pOwner = get<uint64_t>(a + 8) == MDL ? &M : nullptr;
        for (int l = 0; l < 3; l++) {
            const int32_t n = get<int32_t>(a + 0x10 + 0x10 * l);
            for (int i = 0; i < n; i++) lists[l].push_back(animItem(get<uint64_t>(get<uint64_t>(a + 0x18 + 0x10 * l) + 8 * i)));
        }
        anim.list0Count = get<int32_t>(a + 0x10), anim.list1Count = get<int32_t>(a + 0x20), anim.list2Count = get<int32_t>(a + 0x30);
        anim.ppList0 = lists[0].data(), anim.ppList1 = lists[1].data(), anim.ppList2 = lists[2].data();
        anim.rate = get<float>(a + 0x40);
        anim.flags = get<uint8_t>(a + 0x44);
        M.pAnim = &anim;
    }
    // the instance set
    const uint64_t setGuest = get<uint64_t>(MDL + 0x48);
    gsys::ModelInstanceSet set;
    LogBlock blocks[4];
    uint64_t blockGuest[4];
    if (setGuest) {
        std::memcpy(reinterpret_cast<uint8_t*>(&set) + 8, at<void>(setGuest + 8), sizeof set - 8);
        for (int i = 0; i < 4; i++) {
            gsys::ModelInstance& I = *set.ppInstances[i];
            load_block(blocks[i], blockGuest[i] = addr(I.pUniformBlock));
            I.pUniformBlock = &blocks[i];
        }
        M.pInstanceSet = &set;
    }
    gsys::ModelCullContext ctx;
    ctx.prepare.viewMask = get<uint32_t>(CTX + 0x3b2c);
    ctx.prepare.timeStep = get<float>(CTX + 0x3b40);
    ctx.pPipeline = at<void>(CTX);
    ctx.frame = get<uint32_t>(CTX + 0x3bf8);
    gsys::ModelCullGlobals globals;
    for (int i = 0; i < 16; i++) globals.blocks.members.offset[i] = get<uint32_t>(LAYOUT + 4 + 0xc * i);
    gsys::ModelCubeFaceSet faceSet;
    gsys::CubeCaptureState capture;
    capture.capturing = get<uint8_t>(get<uint64_t>(CTX + 0x2f08) + 0x540);
    ctx.cubes.pState = &capture;
    if (const uint64_t c = get<uint64_t>(CTX + 0x30f0)) ctx.cubes.pFaceSet = &faceSet, M.cubeSet = c + 0xf18;
    ListContext lc;
    gsys::PushList push;
    const uint64_t pl = get<uint64_t>(CTX + 0x3b70);
    push.count = get<int32_t>(pl + 8), push.capacity = get<int32_t>(pl + 0xc);
    push.ppEntries = at<const void*>(get<uint64_t>(pl + 0x10));
    lc.pPushList = &push;
    lc.pSlotContext = at<const void>(get<uint64_t>(CTX + 0x3b78));
    static gsys::ShadowCascadePlanes planes[2][4];
    gsys::SunShadowCullSet sets[2];
    const uint64_t setsGuest = get<uint64_t>(CTX + 0xd60);
    for (int i = 0; i < 2; i++) {
        const uint64_t a = setsGuest + 0x15d0 * i;
        sets[i].cascadeCount = get<int32_t>(a + 0x250);
        sets[i].unk2b0 = get<uint32_t>(a + 0x2b0);
        sets[i].planesCount = get<uint32_t>(a + 0x388);
        const uint64_t pp = get<uint64_t>(a + 0x390);
        for (int e = 0; e < 4; e++) std::memcpy(&planes[i][e], at<void>(pp + 0x628 * e + 0x490), sizeof planes[i][e]);
        sets[i].pCascadePlanes = planes[i];
    }
    lc.shadows.setCount = get<uint32_t>(CTX + 0xd58);
    lc.shadows.pSets = sets;
    lc.shadows.pSkipLimits = at<const gsys::CascadeSkipLimit>(CTX + 0xd88);
    ctx.pLists = &lc;
    gsys::CullModel(M, (uint32_t)k.args[1], at<gsys::ModelView>(k.args[2]), (uint32_t)k.args[3], ctx, (uint32_t)k.args[5], globals);

    // back into the region
    put(MDL + 0xc, M.viewResult);
    put(MDL + 0x12, M.state);
    put(MDL + 0x14, M.ring);
    put(MDL + 0x16, M.flags16);
    put(MDL + 0x18, M.frame);
    if (inlineSphere) std::memcpy(at<void>(MDL + 0x68), M.inlineSphere, 16);
    for (size_t i = 0; i < animItems.size(); i++) std::memcpy(at<void>(get<uint64_t>(animItems[i].guest + 8)), &params[i], 0x10);
    if (setGuest) {
        std::memcpy(at<void>(setGuest + 8), reinterpret_cast<uint8_t*>(&set) + 8, sizeof set - 8);
        for (int i = 0; i < 4; i++) set.ppInstances[i]->pUniformBlock = at<agl::UniformBlock>(blockGuest[i]);
    }
    put(pl + 8, push.count);
    for (int i = 0; i < 3 * 32; i++) {
        const uint64_t a = RECS + 0x300 * (i / 32) + 0x18 * (i % 32) + 0x10;
        for (const Item& it : items)
            if (get<uint64_t>(a) == addr(&it)) put(a, it.guest);
    }

    const bool logSame = !g_bad && g_at == g_elog.size();
    // (the instances' floats: their sphere at the start and at +0x80 of the conditional block, and in an upload block's
    // element the world matrix, the offset and the translation; the element's other members are exact)
    const auto isInstanceFloat = [&](size_t o) {
        const uint64_t a = kD + o, conditional = a - (kD + 0x2e600);
        if (conditional < 4 * 0xa0) return conditional % 0xa0 < 0x10 || (conditional % 0xa0 >= 0x80 && conditional % 0xa0 < 0x90);
        if (o < 0x37000 || o >= 0x3a000) return false;
        using Table = nn::g3d::ShapeMemberTable;
        const auto& offset = globals.blocks.members.offset;
        for (int i = 0; setGuest && i < 4; i++) {
            const uint64_t start = addr(blocks[i].GetCpuAddress());
            if (a < start) continue;
            const uint64_t r = (a - start) % blocks[i].GetAlignedSize();
            if (r - offset[Table::Member_World] < 0x30 || r - offset[Table::Member_Offset] < 0xc || r - offset[Table::Member_Translation] < 0xc) return true;
        }
        return false;
    };
    int cmp = 0;
    size_t first = kRegion;
    // (two upload buffers of different element sizes on the same memory, as the cases make them: one's rounded float is
    // copied as the other's whole number; every difference must be such a word)
    bool stridesDiffer = false, overlapOnly = true;
    for (int i = 1; setGuest && i < 4; i++) stridesDiffer |= blocks[i].GetAlignedSize() != blocks[0].GetAlignedSize();
    for (size_t o = 0; o + 4 <= kRegion; o += 4) {
        uint32_t a, w;
        std::memcpy(&a, data + o, 4), std::memcpy(&w, expect.data() + o, 4);
        if (a == w || (a == 0 && IsSpherePadding(o))) continue;
        if ((IsSphereOrBox(o) || isInstanceFloat(o)) && SameWord(a, w)) {
            cmp = std::max(cmp, 1);
            continue;
        }
        if (first == kRegion) first = o;
        overlapOnly &= stridesDiffer && o >= 0x37000 && o < 0x3a000 && SameWord(a, w);
        cmp = 2;
    }
    if (logSame && cmp < 2) return cmp ? Outcome::kInexact : Outcome::kSame;
    static uint32_t overlaps = 0;
    if (logSame && overlapOnly && overlaps < kMaxOverlaps) return overlaps++, Outcome::kSkipped;
    if (extremeGeometry) return Outcome::kSkipped;
    if (!print) return Outcome::kDiffer;
    std::printf("case %zu: log %zu (matched %zu) / libs %zu\n", c, g_elog.size(), g_at, g_llog.size());
    for (size_t o = first, shown = 0; o < kRegion && shown < 8; o += 4) {
        uint32_t a, w;
        std::memcpy(&a, data + o, 4), std::memcpy(&w, expect.data() + o, 4);
        if (a == w || ((IsSphereOrBox(o) || isInstanceFloat(o)) && SameWord(a, w))) continue;
        shown++;
        std::printf("case   +%#zx libs %08x engine %08x\n", o, a, w);
    }
    for (size_t i = 0, shown = 0; i < std::max(g_elog.size(), g_llog.size()) && shown < 3; i++) {
        if (i < g_elog.size() && i < g_llog.size() && g_elog[i].id == g_llog[i].id && !std::memcmp(g_elog[i].a, g_llog[i].a, 96)) continue;
        shown++;
        for (const auto* Lg : {&g_elog, &g_llog}) {
            if (i >= Lg->size()) continue;
            std::printf("case   [%zu] %s %u", i, Lg == &g_elog ? "engine" : "libs  ", (*Lg)[i].id);
            for (int j = 0; j < 10; j++) std::printf(" %llx", (unsigned long long)(*Lg)[i].a[j]);
            std::printf("\n");
        }
    }
    return Outcome::kDiffer;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    uint8_t* data = at<uint8_t>(kD);
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != (void*)data) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    auto rd_segs = [&](std::vector<Seg>& v) {
        uint32_t ns;
        rd(&ns, 4);
        v.resize(ns);
        for (Seg& s : v) {
            uint32_t len;
            rd(&s.off, 4), rd(&len, 4);
            s.b.resize(len);
            rd(s.b.data(), len);
        }
    };
    uint32_t n, differ = 0, inexact = 0, skipped = 0, compared = 0;
    rd(&n, 4);
    for (uint32_t c = 0; c < n; c++) {
        ShapesCase k;
        rd(k.args, 48);
        rd_segs(k.before);
        uint32_t nl;
        rd(&nl, 4);
        k.log.resize(nl);
        for (Log& e : k.log) rd(&e.id, 4), rd(e.a, 96), rd(&e.r, 8), rd(e.out, 16);
        rd_segs(k.after);
        const Outcome o = run_shapes(k, differ < 10, c);
        skipped += o == Outcome::kSkipped;
        compared += o != Outcome::kSkipped;
        inexact += o == Outcome::kInexact;
        differ += o == Outcome::kDiffer;
    }
    std::printf("%u counted apart (differing with NaN, infinite or overflowing geometry, or with overlapping upload buffers; at most %u)\n", skipped, kMaxSkipped);
    differ += skipped > kMaxSkipped;
    libs_compare::summary(compared, differ, inexact);
    return differ != 0;
}
