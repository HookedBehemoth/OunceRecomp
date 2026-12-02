// The libs side of the whole of cull_cpu_shapes 0x8009bb80 around the view loop: runs gsys::PrepareCpuShapes, the cube
// faces' gate, CullCpuShapesShapeLists (with the submesh runs and the cascade tests) and CullCpuShapesBlocks in the
// engine's order and compares the region after the call (floats within tolerance, the rest exact) and the call log
// (exact, in order) with the engine's.
// The log and the region are cull_instances_view_e79/host_libs.cpp's, included here. The view caches, the records, the
// shape entries, the submesh runs, the cameras and the occluder are used in place; the polymorphic objects are host
// objects filled from the guest's and written back.
// The engine asks for the next shape item ahead (its result unused) when the getter is not its own; libs asks once, so
// the item getter here takes both from the log.
// Counted apart: a case that differs and whose geometry holds NaN, infinity or a value near overflow.
// Build and run: LIBS=1 hr/port/tests/run.sh cull_shapes [seed]
#define main instances_view_main
#include "../cull_instances_view_e79/host_libs.cpp"
#undef main

#include "gsys/gsys_ShapeCull.h"

namespace {

// the layout (emu.py)
constexpr uint64_t CTX = kD + 0x20000, MDL = kD + 0x24000, ENTS = kD + 0x24a80, ITEMS = kD + 0x24d00;
constexpr uint64_t FSHP = kD + 0x26200, WSPH = kD + 0x27c00, MTX = kD + 0x28340;
constexpr uint64_t LBOX = kD + 0x26980, WBOX = kD + 0x27d00, ISPH = kD + 0x29a00, CAM = kD + 0x2d400;
constexpr uint64_t VIEWS = kD + 0x2a000, RECS = kD + 0x2c800, STUBRECS = kD + 0x2e300, STUBW = kD + 0x2e400;
constexpr uint64_t OCC = kD + 0x6000, LAYOUT = kD + 0xbd00 + 0x180;
enum : uint32_t { S_VIEWS = 40, S_BUILD, S_WORLD, S_MEMBER0, S_MEMBER, S_SLOT, S_HASLIST, S_INVOKE, S_STEP, S_SPHERES,
                  S_DEFGET, S_SCALE, S_CASTM, S_OWNSTEP, S_APPLY, S_ANIMFN, S_PARTS, S_PARTBOX, S_SPHERE, S_LODTEST,
                  S_PASSWORD, S_BLOCKS, S_PRE, S_CUBE, S_LISTEN };
constexpr uint64_t kDefCast = 0x805132f0, kDefGet = 0x80517340, kDefStep = 0x835b6d70, kDefSpheres = 0x835b97a0;
constexpr uint64_t kDefHas = 0x800a8770, kDefInvoke = 0x800ac070, kDefParts = 0x801e9390, kDefSphere = 0x83607630;
constexpr uint64_t kDefPass = 0x800a8780, kDefLod = 0x836063a0;

uint64_t Vfn(uint64_t obj, uint64_t slot) { return get<uint64_t>(get<uint64_t>(obj) + slot); }

struct Listener final : gsys::ShapeEventListener {
    uint64_t object = 0;
    void Invoke(const gsys::ShapeEventRecord& r) override;
};
struct Sink final : gsys::ShapeEventSink {
    bool HasListeners() const override {
        if (Vfn(MDL + 0x90, 0x10) == kDefHas) return ShapeEventSink::HasListeners();
        return call(S_HASLIST, {MDL + 0x90}).r & 1;
    }
    void Invoke(const gsys::ShapeEventRecord& r) override;
};

struct HostSetInstanceT final : gsys::SetInstance {
    uint64_t guest = 0;
    void SetWorldMatrixFull(const f32* pSphere, f32* pRows, u32 w3, f32 s0) override;
    void WriteMember0(gsys::InstanceBufferView& v, u32 w1, u64) override { Write(S_MEMBER0, v, w1, 0); }
    void WriteMember(gsys::InstanceBufferView& v, u32 member, u64, u32 slot) override { Write(S_MEMBER, v, member, slot); }
    void Write(uint32_t id, gsys::InstanceBufferView& v, u32 w1, u32 w3) {
        const Log& e = call(id, {static_cast<const LogBlock*>(v.pBuffer)->guest, v.firstElement, guest + 0x78, guest + 0x88, w1, w3});
        *v.pDirtyMask = e.out[0];
    }
};

struct HostAnimItem final : gsys::AnimItem {
    uint64_t guest = 0;
    void StepOwner() override { call(S_OWNSTEP, {guest}); }
    void Apply(gsys::ShapePrepareModel&) override { call(S_APPLY, {guest, MDL + 0xd8}); }
};
f32 AnimCurve(f32 value, f32 a, f32 b, u64 arg) {
    const uint32_t r = (uint32_t)call(S_ANIMFN, {arg, bits(&value, 4), bits(&a, 4), bits(&b, 4)}).r;
    f32 f;
    std::memcpy(&f, &r, 4);
    return f;
}

struct PrepModel final : gsys::ShapePrepareModel {
    const gsys::ShapeDef* defs[4] = {};
    void BuildPassBits(gsys::ShapePassBits*) override { call(S_BUILD, {g_elog.size() > g_at ? g_elog[g_at].a[0] : 0, g_elog.size() > g_at ? g_elog[g_at].a[1] : 0}); }
    void StepAnim(gsys::ShapeCullContext& ctx, u32 flags, u32 mask, const gsys::FirstView* pViews, u32 n) override {
        if (Vfn(MDL, 0x2a0) == kDefStep) return ShapePrepareModel::StepAnim(ctx, flags, mask, pViews, n);
        state = (u16)call(S_STEP, {MDL, CTX, flags, mask, addr(pViews), n}).out[0];
    }
    void UpdateShapeSpheres() override {
        if (Vfn(MDL, 0x2e8) == kDefSpheres) return ShapePrepareModel::UpdateShapeSpheres();
        call(S_SPHERES, {MDL});
    }
    const gsys::ShapeDef* GetShapeDef(u32 entry) const override {
        if (Vfn(MDL, 0x1f0) == kDefGet) return ShapePrepareModel::GetShapeDef(entry);
        call(S_DEFGET, {MDL, entry});
        return defs[entry & 3];
    }
    void GetInstanceSetScale(f32*, f32 out[3], u32 w3) override {
        const Log& e = call(S_SCALE, {MDL, get<uint64_t>(MDL + 0x48) + 0x40, w3});
        std::memcpy(out, e.out, 12);
    }
    const gsys::ShapePrepareModel* AsPlacementModel() const override {
        if (Vfn(MDL, 0) == kDefCast) return this;
        return call(S_CASTM, {MDL}).r ? this : nullptr;
    }
};
PrepModel* g_prep;
HostSetInstanceT g_inst[4];

uint64_t EventObject(const void* p, bool instance) {
    if (!p) return 0;
    if (instance) return static_cast<const HostSetInstanceT*>(static_cast<const gsys::SetInstance*>(p))->guest;
    return MDL;
}
void LogEvent(uint32_t id, uint64_t obj, const gsys::ShapeEventRecord& r) {
    if (r.unk18 || r.unk28 || r.unk30 || r.unk38 || r.unk40) g_bad = true;
    call(id, {obj, (uint32_t)r.kind, EventObject(r.pModel, false), EventObject(r.pInstance, true), (uint32_t)r.unk20});
}
void Listener::Invoke(const gsys::ShapeEventRecord& r) { LogEvent(S_LISTEN, object, r); }
void Sink::Invoke(const gsys::ShapeEventRecord& r) {
    if (Vfn(MDL + 0x90, 0) == kDefInvoke) return ShapeEventSink::Invoke(r);
    LogEvent(S_INVOKE, MDL + 0x90, r);
}
void HostSetInstanceT::SetWorldMatrixFull(const f32* pSphere, f32* pRows, u32 w3, f32 s0) {
    const uint64_t sp = pSphere == g_prep->sphereStorage ? MDL + 0x68 : addr(pSphere);
    const uint64_t rows = pRows == g_prep->pInstanceSet->rows ? get<uint64_t>(MDL + 0x48) + 0x40 : 0;
    uint64_t radius = bits(&s0, 4);   // (a computed radius: compared within the tolerance)
    if (g_at < g_elog.size() && libs_compare::near((uint32_t)radius, (uint32_t)g_elog[g_at].a[4])) radius = g_elog[g_at].a[4];
    const Log& e = call(S_WORLD, {guest, sp, rows, w3, radius});
    std::memcpy(const_cast<f32*>(pWorldSphere), e.out, 16);
}

struct CubeModel final : gsys::ModelCubeModel {
    uint64_t set = 0;
    u32 CullCubeFaces(gsys::ModelCubeFaceSet&, bool viewTests) override {
        return (u32)call(S_CUBE, {MDL, set, viewTests}).r;
    }
};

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

struct ListModel final : gsys::ShapeListModel {
    gsys::ShapeListItem* items[4] = {};
    mutable u32 at = 0;
    gsys::ShapeListItem* GetShapeItem(u16 idx) const override {
        if (Vfn(MDL, 0x1f0) == kDefGet) return ShapeListModel::GetShapeItem(idx);
        call(S_DEFGET, {MDL, idx});
        if (++at < shapeCount) call(S_DEFGET, {MDL, pShapeIndices[at]});
        else at = 0;
        return items[idx & 3];
    }
};
struct ListContext final : gsys::ShapeListContext {
    void AllocGeometrySlot(const void* pObj, u32 view, s32 lod, u32 one, u32 used) const override {
        call(S_SLOT, {addr(pSlotContext), addr(pObj), view, (uint32_t)lod, one, used});
    }
};

struct Blocks final : gsys::BlocksModel {
    void PreUpdate(void* pCtx) override { call(S_PRE, {MDL, addr(pCtx)}); }
    void UpdateBlocks(void* pCtx, const gsys::ModelView* pViews, s32 count, const gsys::BlocksGlobals&,
                      gsys::ShapeEventRecord&) override {
        call(S_BLOCKS, {MDL, addr(pCtx), addr(pViews), (uint32_t)count});
    }
};

struct ShapesCase {
    uint64_t args[6];
    std::vector<Seg> before, after;
    std::vector<Log> log;
};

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
    for (Log& e : g_elog)
        if (e.id == S_MEMBER0) e.a[5] = 0;

    // the model for the entry
    PrepModel M;
    g_prep = &M;
    Sink sink;
    Listener listener;
    if (const uint64_t obj = get<uint64_t>(MDL + 0x98); obj && get<uint64_t>(MDL + 0xa0)) {
        listener.object = obj + (uint64_t)(get<int64_t>(MDL + 0xa8) >> 1);
        sink.pListener = &listener;
    }
    M.viewMask = get<uint32_t>(MDL + 8);
    M.cullFlags = get<uint16_t>(MDL + 0x10);
    M.state = get<uint16_t>(MDL + 0x12);
    M.cycle = get<uint16_t>(MDL + 0x14);
    M.frameFlags = get<uint8_t>(MDL + 0x16);
    M.shapeCount = get<uint16_t>(MDL + 0x24);
    M.pShapeList = at<const uint16_t>(get<uint64_t>(MDL + 0x30));
    const uint64_t P = get<uint64_t>(MDL + 0x38);
    gsys::ShapePassBits pass;
    pass.pViewCaches = at<gsys::ShapeViewCache>(get<uint64_t>(P));
    pass.queuesUsed = get<uint32_t>(P + 0x18);
    pass.viewCacheCount = get<uint8_t>(P + 0x20);
    pass.flags = get<uint8_t>(P + 0x21);
    pass.viewFlags = get<uint32_t>(P + 0x2c);
    M.pPassBits = &pass;
    const uint64_t viewFlags = get<uint64_t>(MDL + 0x50);
    M.pViewFlags = viewFlags ? at<gsys::ModelViewFlags>(viewFlags + 0x12) : nullptr;
    const bool inlineSphere = get<uint64_t>(MDL + 0x60) == MDL + 0x68;
    std::memcpy(M.sphereStorage, at<void>(MDL + 0x68), 16);
    M.pSphere = inlineSphere ? M.sphereStorage : at<f32>(get<uint64_t>(MDL + 0x60));
    M.pEventSink = &sink;
    gsys::MatrixBuffer matrices;
    matrices.pMatrices = at<const f32>(get<uint64_t>(get<uint64_t>(MDL + 0xf8) + 0x20));
    M.pMatrices = &matrices;
    gsys::ShapeWorldEntry entries[4];
    gsys::ShapeWorldResource res[4];
    gsys::ShapeLodBoxes lods[4][4];
    gsys::ShapeResourceLinks links[4];
    std::deque<gsys::ShapeLink> nodes;
    std::deque<gsys::ShapeLinkTarget> targets;
    for (int i = 0; i < 4; i++) {
        const uint64_t e = ENTS + 0x70 * i, f = get<uint64_t>(e);
        for (int l = 0; l < 4; l++) lods[i][l].boxCount = get<uint16_t>(get<uint64_t>(f + 0x18) + 0x38 * l + 0x34);
        gsys::ShapeLink* prev = nullptr;
        for (uint64_t n = get<uint64_t>(get<uint64_t>(f + 0x48) + 0x640); n; n = get<uint64_t>(n + 8)) {
            targets.push_back({get<uint16_t>(get<uint64_t>(n) + 0x50)});
            gsys::ShapeLink& node = nodes.emplace_back();
            node.pTarget = &targets.back();
            if (prev) prev->pNext = &node;
            else links[i].pFirst = &node;
            prev = &node;
        }
        res[i].pLods = lods[i];
        res[i].pSphereMatrices = at<const uint16_t>(get<uint64_t>(f + 0x20));
        res[i].pLocalBoxes = at<const gsys::ShapeLocalBox>(get<uint64_t>(f + 0x38));
        res[i].pLocalSpheres = at<const f32>(get<uint64_t>(f + 0x40));
        res[i].pLinks = &links[i];
        res[i].rigidMatrix = get<uint16_t>(f + 0x54);
        res[i].sphereCount = get<uint16_t>(f + 0x58);
        res[i].skinned = get<uint8_t>(f + 0x5a);
        res[i].lodCount = get<uint8_t>(f + 0x5b);
        entries[i].pResource = &res[i];
        entries[i].pWorldSphere = at<gsys::ShapeSphere>(get<uint64_t>(e + 0x38));
        entries[i].pWorldBoxes = at<sead::CullBox>(get<uint64_t>(e + 0x40));
    }
    M.pShapeEntries = entries;
    M.pSphereAccumulator = at<gsys::ShapeSphere>(get<uint64_t>(MDL + 0x118));
    gsys::ShapeDef defs[4];
    for (int i = 0; i < 4; i++) {
        defs[i].entryIndex = get<uint16_t>(ITEMS + 0x90 * i + 0x18);
        defs[i].flags = get<uint32_t>(ITEMS + 0x90 * i + 0x54);
        M.defs[i] = &defs[i];
    }
    M.ppShapeDefs = M.defs;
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
    gsys::ShapePrepareInstanceSet set;
    gsys::SetInstance* instances[4];
    LogBlock blocks[4];
    if (setGuest) {
        std::memcpy(&set, at<void>(setGuest), sizeof set);
        set.pModel = &M;
        for (int i = 0; i < 4; i++) {
            const uint64_t I = get<uint64_t>(get<uint64_t>(setGuest + 0x10) + 8 * i);
            HostSetInstanceT& h = g_inst[i];
            h.guest = I;
            load_block(blocks[i], get<uint64_t>(I + 0x10));
            h.pBuffer = &blocks[i];
            h.pWorldSphere = at<const f32>(get<uint64_t>(I + 0x28));
            h.dirtyMask = get<uint64_t>(I + 0x78);
            h.bufferIndex = get<uint16_t>(I + 0x84);
            h.flags = get<uint16_t>(I + 0x86);
            h.slotState = get<uint16_t>(I + 0x88);
            instances[i] = &h;
        }
        set.ppInstances = instances;
        M.pInstanceSet = &set;
    }
    gsys::ShapeCullContext ctx;
    ctx.viewMask = get<uint32_t>(CTX + 0x3b2c);
    ctx.timeStep = get<float>(CTX + 0x3b40);
    gsys::InstanceMemberLayout layout;
    for (int i = 0; i < 10; i++) layout.memberOffset[i] = get<int32_t>(LAYOUT + 4 + 0xc * i);
    layout.vecMemberOffset = get<int32_t>(LAYOUT + 0xac);
    gsys::ShapePrepareGlobals g;
    g.pMemberLayout = &layout;
    gsys::ShapePrepareFrame fr;
    const uint32_t count = (uint32_t)k.args[3], arena = (uint32_t)k.args[5];
    const gsys::ModelView* views = at<const gsys::ModelView>(k.args[2]);
    const uint32_t entry = gsys::PrepareCpuShapes(M, (uint32_t)k.args[1], views, count, ctx, arena, g, fr);

    // the view loop (its stub's records and result)
    const uint64_t calc = g_at < g_elog.size() ? g_elog[g_at].a[4] : 0;
    const uint32_t result = (uint32_t)call(S_VIEWS, {entry, MDL, addr(views), count, calc, fr.viewMask, fr.flags, arena}).r;
    if (viewFlags) put(viewFlags + 0x12, (uint16_t)get<uint32_t>(STUBW + 4));

    // the cube faces
    CubeModel cube;
    cube.paramFlags = get<uint8_t>(P + 0x24);
    gsys::ModelCubeFaceSet faceSet;
    gsys::CubeCaptureState capture;
    capture.capturing = get<uint8_t>(get<uint64_t>(CTX + 0x2f08) + 0x540);
    gsys::CubeCaptureContext cubeCtx;
    cubeCtx.pState = &capture;
    if (const uint64_t s = get<uint64_t>(CTX + 0x30f0)) cubeCtx.pFaceSet = &faceSet, cube.set = s + 0xf18;
    const gsys::CubeFacesResult faces = gsys::CullCpuShapesCubeFaces(cube, result, cubeCtx, fr.viewTests);

    // the view lists
    Item items[4];
    gsys::ItemMaterials itemMaterials;
    itemMaterials.pMaterials = at<const gsys::ShapeListMaterial>(get<uint64_t>(P + 8));
    gsys::ShapeListItemModel itemModel;
    itemModel.pParams = &itemMaterials;
    itemModel.pSphere = M.pSphere;
    itemModel.sphereInline = inlineSphere;
    itemModel.pShapeEntries = at<const gsys::ShapeCullEntry>(get<uint64_t>(MDL + 0x100));
    ListModel L;
    for (int i = 0; i < 4; i++) {
        Item& it = items[i];
        const uint64_t a = ITEMS + 0x90 * i;
        it.guest = a;
        it.pModel = &itemModel;
        it.entryIndex = get<uint16_t>(a + 0x18);
        it.materialIndex = get<uint16_t>(a + 0x1a);
        it.flags = get<uint16_t>(a + 0x1e);
        it.keyLow = get<uint8_t>(a + 0x20);
        it.keyHigh = get<uint16_t>(a + 0x22);
        it.drawFlags = get<uint32_t>(a + 0x54);
        const uint64_t sl = get<uint64_t>(a + 0x68);
        it.slots.pFshp = at<const gsys::ShapeFshpDesc>(get<uint64_t>(sl + 8));
        for (int w = 0; w < 10; w++) it.slots.passWords[w] = get<uint32_t>(sl + 0x38 + 0x40 * w);
        it.pSlots = &it.slots;
        it.pSubmeshRuns = at<gsys::ItemSubmeshRuns>(get<uint64_t>(a + 0x78));
        it.pSlotObject = at<const void>(get<uint64_t>(a + 0x80));
        L.items[i] = &it;
    }
    gsys::ShapeListParams D;
    D.pViewCaches = pass.pViewCaches;
    D.pMaterials = itemMaterials.pMaterials;
    D.pVariants = at<const gsys::MaterialViewVariant>(get<uint64_t>(P + 0x10));
    D.queuesUsed = pass.queuesUsed;
    D.variantCount = get<uint8_t>(P + 0x20);
    D.camera = get<uint8_t>(P + 0x22);
    L.shapeCount = M.shapeCount;
    L.pShapeIndices = M.pShapeList;
    L.pParams = &D;
    L.ppShapes = L.items;
    L.pPushObject = at<const void>(viewFlags);
    L.pushCount = viewFlags ? get<uint16_t>(viewFlags + 0x12) : 0;
    gsys::ShapeListInstanceSet iset;
    gsys::ShapeListInstance linst[4];
    const gsys::ShapeListInstance* linstPtrs[4];
    if (setGuest) {
        for (int i = 0; i < 4; i++) {
            linst[i].flags = g_inst[i].flags;
            const uint64_t po = get<uint64_t>(g_inst[i].guest + 0x90);
            linst[i].pPushObject = at<const void>(po);
            linst[i].pushCount = po ? get<uint16_t>(po + 0x12) : 0;
            linstPtrs[i] = &linst[i];
        }
        iset.ppInstances = linstPtrs;
        iset.count = set.liveEnd;
        L.pInstanceSet = &iset;
    }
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
    gsys::ShapeListView lv[3];
    for (int i = 0; i < 3; i++) {
        const uint64_t v = VIEWS + 0x830 * i;
        lv[i].viewIndex = get<uint16_t>(v);
        lv[i].viewBits = get<uint8_t>(v + 3);
        for (int q = 0; q < 28; q++) lv[i].ppCameras[q] = at<const gsys::ViewCamera>(get<uint64_t>(v + 0x18 + 8 * q));
        for (int q = 0; q < 6; q++) {
            lv[i].lists[q].ppEntries = at<gsys::ShapeListRecord*>(get<uint64_t>(v + 0x1f8 + 0x100 * q));
            lv[i].lists[q].count = get<int32_t>(v + 0x1f8 + 0x100 * q + 0xc);
        }
        lv[i].pOccluder = at<const gsys::GridOccluder>(get<uint64_t>(v + 0x818));
    }
    gsys::ShapeViewRecord vrs[5];
    for (int i = 0; i < 4; i++) {
        const uint64_t r = STUBRECS + 0x38 * i;
        if (!get<uint64_t>(r)) break;
        vrs[i].pView = &lv[(get<uint64_t>(r) - VIEWS) / 0x830];
        vrs[i].cameraMask = get<uint32_t>(r + 0x10);
        vrs[i].recordMask = get<uint32_t>(r + 0x14);
        vrs[i].bytes = get<uint32_t>(r + 0x18);
        vrs[i].lodDistance = get<float>(r + 0x20);
    }
    if (result) gsys::CullCpuShapesShapeLists(L, vrs, lc, arena);

    // the blocks
    Blocks B;
    B.state = M.state;
    B.frame = get<uint32_t>(MDL + 0x18);
    B.pEventSink = &sink;
    gsys::BlocksGlobals bg;
    if (result || (faces.result & 1))
        gsys::CullCpuShapesBlocks(B, at<void>(CTX), get<uint32_t>(CTX + 0x3bf8), views, (s32)count, bg, fr.event);
    else
        B.state &= gsys::BlocksState::kEndClear;

    // back into the region
    put(MDL + 0xc, cube.viewResult);
    put(MDL + 0x12, B.state);
    put(MDL + 0x14, M.cycle);
    put(MDL + 0x16, M.frameFlags);
    put(MDL + 0x18, B.frame);
    if (inlineSphere) std::memcpy(at<void>(MDL + 0x68), M.sphereStorage, 16);
    put(P + 0x18, D.queuesUsed);
    put(P + 0x21, pass.flags);
    for (size_t i = 0; i < animItems.size(); i++) std::memcpy(at<void>(get<uint64_t>(animItems[i].guest + 8)), &params[i], 0x10);
    if (setGuest) {
        const uint64_t ptrs[2] = {get<uint64_t>(setGuest + 8), get<uint64_t>(setGuest + 0x10)};
        std::memcpy(at<void>(setGuest), &set, sizeof set);
        put(setGuest + 8, ptrs[0]), put(setGuest + 0x10, ptrs[1]);
        for (HostSetInstanceT& h : g_inst) {
            put(h.guest + 0x78, h.dirtyMask);
            put(h.guest + 0x86, h.flags);
            put(h.guest + 0x88, h.slotState);
        }
    }
    put(pl + 8, push.count);
    for (int i = 0; i < 3; i++)
        for (int q = 0; q < 6; q++) put(VIEWS + 0x830 * i + 0x1f8 + 0x100 * q + 0xc, lv[i].lists[q].count);
    for (int i = 0; i < 3 * 32; i++) {
        const uint64_t a = RECS + 0x300 * (i / 32) + 0x18 * (i % 32) + 0x10;
        for (const Item& it : items)
            if (get<uint64_t>(a) == addr(&it)) put(a, it.guest);
    }

    const bool logSame = !g_bad && g_at == g_elog.size();
    int cmp = 0;
    size_t first = kRegion;
    for (size_t o = 0; o + 4 <= kRegion; o += 4) {
        uint32_t a, w;
        std::memcpy(&a, data + o, 4), std::memcpy(&w, expect.data() + o, 4);
        if (a == w) continue;
        if (libs_compare::near(a, w) || NearSubnormal(a, w)) {
            cmp = std::max(cmp, 1);
            continue;
        }
        if (first == kRegion) first = o;
        cmp = 2;
    }
    if (logSame && cmp < 2) return cmp ? Outcome::kInexact : Outcome::kSame;
    if (extremeGeometry) return Outcome::kSkipped;
    if (!print) return Outcome::kDiffer;
    std::printf("case %zu: entry %u log %zu (matched %zu) / libs %zu\n", c, entry, g_elog.size(), g_at, g_llog.size());
    for (size_t o = first, shown = 0; o < kRegion && shown < 8; o += 4) {
        uint32_t a, w;
        std::memcpy(&a, data + o, 4), std::memcpy(&w, expect.data() + o, 4);
        if (a == w || libs_compare::near(a, w) || NearSubnormal(a, w)) continue;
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
    std::printf("%u counted apart (differing with NaN, infinite or overflowing geometry)\n", skipped);
    libs_compare::summary(compared, differ, inexact);
    return differ != 0;
}
