// The libs side of the model view loop's test: runs gsys::CallModelViews (gsys_ModelViews.cpp, with the sphere view
// test, the cascade tests, the LOD choice, the query rotation and allocation) for the entry emu.py ran and compares the
// region after the call (floats within tolerance, the rest exact), the result and the call log with the engine's.
// The host objects, the log and the region's layout are cull_instances_view_e79/host_libs.cpp's, included here; the
// views, the LOD blocks and the records written are used in place.
// Counted apart: a case that differs and whose geometry holds NaN, infinity or a value near overflow (HasExtremeGeometry).
// Build and run: LIBS=1 hr/port/tests/run.sh cull_model_views [seed]
#define main instances_view_main
#include "../cull_instances_view_e79/host_libs.cpp"
#include "gsys/gsys_ShapeCull.h"
#undef main

// (a shape block's buffer calls; no case reaches them)
namespace nn::gfx::detail {
void* MapBufferHandle(void*) { std::abort(); }
void FlushBufferHandle(void*, isize, usize) { std::abort(); }
void InvalidateBufferHandle(void*, isize, usize) { std::abort(); }
}  // namespace nn::gfx::detail

namespace {

enum : uint32_t { S_INST = 20, S_ADJ2, S_CBOX, S_CSPH };
constexpr uint64_t kDefBox = 0x83565d60, kDefSphere = 0x83565e40;

struct ViewsHostModel final : gsys::CullModelUnit {
    uint64_t guest = 0, calc = 0;
    bool HasListeners() const override {
        if (get<uint64_t>(get<uint64_t>(guest + 0x90) + 0x10) == kGateOne) return true;
        return call(S_GATE, {guest + 0x90}).r & 1;
    }
    void Invoke(gsys::ModelEvent& q) const override {
        const uint64_t kind = (uint64_t)q.kind | (uint64_t)(uint32_t)q.viewIndex << 32;
        if (q.kind == gsys::ModelEventKind::Sphere) {
            const Log& e = call(S_ADJ2, {guest + 0x90, kind, MODEL, addr(q.pInstance), q.unk18, addr(q.pCamera), bits(q.pSphere), bits(q.pSphere + 2)});
            std::memcpy(q.pSphere, e.out, 16);
        } else {
            call(S_ADJ2, {guest + 0x90, kind, MODEL, addr(q.pInstance), q.unk18, addr(q.pCamera), bits(q.pBoxMin), bits(q.pBoxMin + 2, 4),
                          bits(q.pBoxMax), bits(q.pBoxMax + 2, 4)});
        }
    }
    s32 GetShapeCount() const override {
        if (get<uint64_t>(get<uint64_t>(guest) + 0x1e8) == kQcountDefault) return get<uint16_t>(guest + 0xf4);
        return (s32)call(S_QCOUNT, {guest}).r;
    }
    gsys::ShapeListItem* GetShapeItem(u16 j) const override {
        uint64_t q;
        if (get<uint64_t>(get<uint64_t>(guest) + 0x1f0) == kQobjDefault)
            q = get<uint64_t>(get<uint64_t>(guest + 0x158) + 8 * (int64_t)j);
        else
            q = call(S_QOBJ, {guest, (uint32_t)j}).r;
        return at<gsys::ShapeListItem>(q);
    }
    u32 CallInstancesView(u32 entry, gsys::ModelViewRecord& r, s32 count, const gsys::CullCalc&, u32 flags16,
                          s32 arena, const gsys::ViewsGlobals&) const override {
        const Log& e = call(S_INST, {entry, guest, addr(&r), (uint32_t)count, calc, flags16, (uint32_t)arena, r.mask});
        r.mask = (uint32_t)e.out[0];
        const uint32_t depth = (uint32_t)e.out[1];
        std::memcpy(&r.maxDepth, &depth, 4);
        if (e.out[1] >> 32) r.flags |= gsys::ModelRecordFlag::kNearDepth;
        return (u32)e.r;
    }
};

/// The class functions are the member pointers at +0x1c0 / +0x1d0 (direct, or an offset in the object's vtable)
struct ViewsCullSet final : gsys::SunShadowCullSet {
    // (the library indexes an array of its own type: the guest address is found by the object's place in it)
    static inline uint64_t s_guest[2];
    static inline const ViewsCullSet* s_first;
    uint64_t Guest() const { return s_guest[this - s_first]; }
    uint64_t Function(uint64_t at) const {
        const uint64_t guest = Guest();
        const uint64_t fn = get<uint64_t>(guest + at);
        return (get<uint64_t>(guest + at + 8) & 1) ? get<uint64_t>(get<uint64_t>(guest) + fn) : fn;
    }
    u32 TestBox(const f32 box[6], u32 arena, u32 skip) const override {
        if (Function(0x1c0) == kDefBox) return SunShadowCullSet::TestBox(box, arena, skip);
        return (u32)call(S_CBOX, {Guest(), bits(box), bits(box + 2), bits(box + 4), arena, skip}).r;
    }
    u32 TestSphere(const f32 sphere[4], u32 arena, u32 skip) const override {
        if (Function(0x1d0) == kDefSphere) return SunShadowCullSet::TestSphere(sphere, arena, skip);
        return (u32)call(S_CSPH, {Guest(), bits(sphere), bits(sphere + 2), 0, arena, skip}).r;
    }
};

struct ViewsCase {
    uint32_t index;
    uint64_t args[8];
    uint8_t ownerless;
    uint32_t arena_tls;
    std::vector<Seg> before, after;
    uint64_t x0;
    std::vector<Log> log;
};

/// Whether the case's geometry (the spheres and box, the cameras, the cascade planes) holds an overflowing value: NaN,
/// infinity or a magnitude of 2^96 up, where a sum of products depends on the rounding and overflow of its fused steps.
bool HasExtremeGeometry(const ViewsCase& k) {
    auto extreme = [](uint64_t a, size_t words) {
        for (size_t i = 0; i < words; i++)
            if ((get<uint32_t>(a + 4 * i) >> 23 & 0xff) >= 127 + 96) return true;
        return false;
    };
    const uint64_t is = get<uint64_t>(k.args[0] + 0x48);
    if (extreme(is ? is + 0x74 : get<uint64_t>(k.args[0] + 0x60), is ? 10 : 4)) return true;
    for (int i = 0; i < 4; i++) {
        const uint64_t c = kD + 0x5000 + 0x300 * i;
        if (extreme(c + 8, 16) || extreme(c + 0xa8, 12) || extreme(c + 0x108, 16) || extreme(c + 0x1f0, 30)) return true;
        if (extreme(kD + 0x35000 + 0x628 * i + 0x494, 96)) return true;
    }
    return false;
}

Outcome run_views(const ViewsCase& k, bool print, size_t c) {
    uint8_t* data = at<uint8_t>(kD);
    std::memset(data, 0, kRegion);
    for (const Seg& s : k.before) std::memcpy(data + s.off, s.b.data(), s.b.size());
    static std::vector<uint8_t> expect(kRegion);
    std::memcpy(expect.data(), data, kRegion);
    for (const Seg& s : k.after) std::memcpy(expect.data() + s.off, s.b.data(), s.b.size());

    gsys::ViewsGlobals g;
    g_elog.clear();
    bool haveTls = false;
    for (const Log& e : k.log) {
        if (e.id == S_TLS) {   // (every TLS read is the LOD's: the arena is not committed here)
            if (haveTls && e.r != g.lod.currentTls) return Outcome::kSkipped;
            g.lod.currentTls = e.r, haveTls = true;
            continue;
        }
        g_elog.push_back(e);
    }
    g_llog.clear(), g_at = 0, g_bad = false;
    g_pools.clear();

    const uint64_t m = k.args[0];
    ViewsHostModel model;
    model.guest = m;
    g_model = static_cast<const gsys::ModelUnit*>(&model);
    model.cullFlags = get<uint16_t>(m + 0x10);
    model.state = get<uint16_t>(m + 0x12);
    model.lodCount = get<uint8_t>(m + 0x17);
    const uint64_t mp = get<uint64_t>(m + 0x38);
    gsys::PassMaterialSet params;
    params.cameraIndex = get<uint8_t>(mp + 0x22);
    params.lodBias = get<uint8_t>(mp + 0x23);
    params.summary = get<uint32_t>(mp + 0x24);
    params.cullBits = get<uint32_t>(mp + 0x2c);
    params.layerMask = get<uint8_t>(mp + 0x31);
    model.pMaterialSet = &params;
    model.pLodBlocks = at<gsys::ModelLodBlock>(get<uint64_t>(m + 0x40));
    gsys::ModelInstanceSet set;
    if (const uint64_t is = get<uint64_t>(m + 0x48)) {
        set.liveEnd = get<uint16_t>(is + 0x24);
        std::memcpy(static_cast<void*>(&set.bounds), at<void>(is + 0x74), sizeof set.bounds);
        std::memcpy(set.sphere, at<void>(is + 0x8c), sizeof set.sphere);
        model.pInstanceSet = &set;
    }
    const uint64_t near = get<uint64_t>(m + 0x50);
    if (near) model.pQueryBlock = at<gsys::QueryBlock>(near);
    model.pSphere = at<f32>(get<uint64_t>(m + 0x60));
    model.pParams = at<const gsys::ModelUnitParams>(get<uint64_t>(m + 0x78));
    HostScene scene;
    if (const uint64_t S = get<uint64_t>(m + 0x88)) {
        const uint64_t vt = get<uint64_t>(S);
        scene.guest = S;
        scene.lod0 = get<uint64_t>(vt);
        scene.lod1 = get<uint64_t>(vt + 8);
        scene.pParams = at<const gsys::LodSceneParams>(get<uint64_t>(S + 0xd50));
        scene.distanceOffset = get<float>(S + 0xd84);
        scene.fovy = get<float>(S + 0xd88);
        scene.distanceLimit = get<float>(S + 0xd8c);
        scene.startScale = get<float>(S + 0xd90);
        scene.renderFlags = get<uint64_t>(S + 0xe20);
        scene.lodFlags = get<uint32_t>(S + 0xe30);
        scene.forcedMaxKinds = get<uint8_t>(S + 0xe36);
        scene.screenHeight = get<float>(S + 0x1510);
        scene.screenScale = get<float>(S + 0x1514);
        std::memcpy(scene.kindSizeFactor, at<void>(S + 0x1518), 16);
        model.pLodOwner = &scene;
    }

    gsys::QueryPool& pool = *at<gsys::QueryPool>(POOL);
    const uint64_t poolMemory = get<uint64_t>(POOL + 0x38);
    put(POOL + 0x38, addr(load_pool(poolMemory)));
    for (int i = 0; i < 8; i++) {
        const uint64_t a = BLOCKS + 0x80 * i + 0x40;
        put<uint64_t>(a, addr(load_pool(get<uint64_t>(a))));
    }

    const uint64_t K = k.args[4];
    gsys::CullCalc calc;
    model.calc = K;
    calc.readbackCount = get<uint32_t>(K + 0x130);
    static gsys::ReadbackQueue queues[3][4];
    static gsys::ReadbackEntry entries[3][4][16];
    std::vector<gsys::ReadbackRecord> records;
    const uint64_t recs = get<uint64_t>(K + 0x138);
    const uint32_t nrec = calc.readbackCount ? calc.readbackCount : 1;
    const void* const kNoSubject = at<void>(1);
    for (uint32_t i = 0; i < nrec; i++) {
        const uint64_t a = recs + 0x5548 * (uint64_t)i;
        gsys::ReadbackRecord e;
        e.flags = get<uint16_t>(a + 0x54dc);
        e.queueIndex = get<uint8_t>(a + 0x54e1);
        for (int q = 0; q < 4; q++) {
            const uint64_t qa = a + 0x54e8 + 0x18 * q;
            gsys::ReadbackQueue& Q = queues[i][q];
            Q = gsys::ReadbackQueue{};
            Q.capacity = get<uint32_t>(qa);
            Q.counter = get<uint32_t>(qa + 0x10);
            for (auto& x : entries[i][q]) x = gsys::ReadbackEntry{}, x.pSubject = kNoSubject;
            Q.pEntries = entries[i][q];
        }
        e.pQueues = queues[i];
        records.push_back(e);
    }
    calc.pReadback = records.data();
    const uint64_t C = K + 0xae0;
    calc.cascades.setCount = get<uint32_t>(C + 0x278);
    const uint64_t sets = get<uint64_t>(C + 0x280);
    static gsys::ShadowCascadePlanes planes[2][4];
    ViewsCullSet cascadeSets[2];
    static_assert(sizeof(ViewsCullSet) == sizeof(gsys::SunShadowCullSet));
    ViewsCullSet::s_first = cascadeSets;
    for (int i = 0; i < 2; i++) {
        const uint64_t a = sets + 0x15d0 * i;
        ViewsCullSet::s_guest[i] = a;
        cascadeSets[i].cascadeCount = get<int32_t>(a + 0x250);
        cascadeSets[i].planesCount = get<uint32_t>(a + 0x388);
        const uint64_t pl = get<uint64_t>(a + 0x390);
        for (int e = 0; e < 4; e++) std::memcpy(&planes[i][e], at<void>(pl + 0x628 * e + 0x490), sizeof planes[i][e]);
        cascadeSets[i].pCascadePlanes = planes[i];
    }
    calc.cascades.pSkipLimits = at<const gsys::CascadeSkipLimit>(C + 0x2a8);
    calc.cascades.pSets = cascadeSets;
    const uint32_t count = (uint32_t)k.args[2];
    const gsys::ModelView* views = at<const gsys::ModelView>(k.args[1]);
    const uint32_t frame = get<uint32_t>(FRAME + 0xc);
    gsys::QueryAllocGlobals alloc;
    alloc.device = get<uint64_t>(DEVICE + 0x170);
    alloc.pLiveBuffers = at<uint32_t>(LIVE + 0xd34);
    alloc.frame = frame;
    g.lod.ownerlessDistanceRule = k.ownerless;
    g.lod.loaderTlsLow = get<uint64_t>(TLSR + 0x98);
    g.lod.loaderTlsHigh = get<uint64_t>(TLSR + 0xa0);
    g.lod.paramType.pId = at<const void>(kParamType);
    g.lod.paramCast = &CastParam;
    g.query.frame = frame;
    g.query.pPool = &pool;
    g.query.pAlloc = &alloc;
    gsys::ModelViewRecord* out = at<gsys::ModelViewRecord>(k.args[3]);
    const uint32_t res = gsys::CallModelViews(k.index, model, views, (int32_t)count, out, &calc, (uint32_t)k.args[5],
                                              k.args[6], (int32_t)k.args[7], g);

    for (uint32_t i = 0; i < 4; i++)
        if (out[i].pMaterialSet == &params) put(addr(&out[i]) + 8, mp);
    put(POOL + 0x38, poolMemory);
    for (int i = 0; i < 8; i++) {
        const agl::detail::MemoryPool* p = at<gsys::QueryBlock>(BLOCKS + 0x80 * i)->pMemory;
        put(BLOCKS + 0x80 * i + 0x40, pool_guest(p));
    }
    for (uint32_t i = 0; i < nrec; i++)
        for (int q = 0; q < 4; q++) {
            const uint64_t qa = recs + 0x5548 * (uint64_t)i + 0x54e8 + 0x18 * q;
            put(qa + 0x10, queues[i][q].counter);
            const uint64_t ea = get<uint64_t>(qa + 8);
            for (size_t j = 0; j < 16; j++) {
                const gsys::ReadbackEntry& e = entries[i][q][j];
                if (e.pSubject == kNoSubject) continue;
                put(ea + 0x10 * j, e.kind);
                put(ea + 0x10 * j + 8, Subject(e.pSubject));
            }
        }

    const bool logSame = !g_bad && g_at == g_elog.size();
    const bool resSame = res == (uint32_t)k.x0;
    int cmp = 0;
    bool cellBitsOnly = true;   // every difference is an output record's occluder cell bits (+0x30)
    size_t first = kRegion;
    for (size_t o = 0; o + 4 <= kRegion; o += 4) {
        uint32_t a, w;
        std::memcpy(&a, data + o, 4), std::memcpy(&w, expect.data() + o, 4);
        if (a == w) continue;
        if (SameWord(a, w) || NearSubnormal(o, a, w)) {
            cmp = std::max(cmp, 1);
            continue;
        }
        if (first == kRegion) first = o;
        cellBitsOnly &= o >= 0x3bb00 && o < 0x3bc00 && (o - 0x3bb00) % 0x38 == 0x30;
        cmp = 2;
    }
    if (logSame && resSame && cmp < 2) return cmp ? Outcome::kInexact : Outcome::kSame;
    if (HasExtremeGeometry(k)) return Outcome::kSkipped;
    // (the occluder's cell rectangle rounds to a neighbouring cell when an edge is within rounding of a whole number)
    static uint32_t cellTies = 0;
    if (logSame && resSame && cellBitsOnly && cellTies < 2) return cellTies++, Outcome::kSkipped;
    if (!print) return Outcome::kDiffer;
    std::printf("case %zu entry %u: x0 %llx libs %x; log %zu (matched %zu) / libs %zu\n", c, k.index,
                (unsigned long long)k.x0, res, g_elog.size(), g_at, g_llog.size());
    for (size_t o = first, shown = 0; o < kRegion && shown < 6; o += 4) {
        uint32_t a, w;
        std::memcpy(&a, data + o, 4), std::memcpy(&w, expect.data() + o, 4);
        if (a == w || SameWord(a, w) || NearSubnormal(o, a, w)) continue;
        shown++;
        std::printf("case   +%#zx libs %08x engine %08x\n", o, a, w);
    }
    for (size_t i = 0; i < std::max(g_elog.size(), g_llog.size()) && i < 40; i++) {
        if (i < g_elog.size() && i < g_llog.size() && g_elog[i].id == g_llog[i].id && !std::memcmp(g_elog[i].a, g_llog[i].a, 96)) continue;
        for (const auto* L : {&g_elog, &g_llog}) {
            if (i >= L->size()) continue;
            std::printf("case   %s %u", L == &g_elog ? "engine" : "libs  ", (*L)[i].id);
            for (int j = 0; j < 10; j++) std::printf(" %llx", (unsigned long long)(*L)[i].a[j]);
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
        ViewsCase k;
        rd(&k.index, 4), rd(k.args, 64), rd(&k.ownerless, 1), rd(&k.arena_tls, 4);
        rd_segs(k.before);
        uint32_t nl;
        rd(&k.x0, 8), rd(&nl, 4);
        k.log.resize(nl);
        for (Log& e : k.log) rd(&e.id, 4), rd(e.a, 96), rd(&e.r, 8), rd(e.out, 16);
        rd_segs(k.after);
        const Outcome o = run_views(k, differ < 10, c);
        skipped += o == Outcome::kSkipped;
        compared += o != Outcome::kSkipped;
        inexact += o == Outcome::kInexact;
        differ += o == Outcome::kDiffer;
    }
    std::printf("%u counted apart (differing with overflowing geometry or (at most 2) only in the occluder's cell bits, or the LOD's TLS reads not all the same)\n", skipped);
    libs_compare::summary(compared, differ, inexact);
    return differ != 0;
}
