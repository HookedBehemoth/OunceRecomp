// The libs/ variant of host.cpp: runs gsys::CallModelInstancesView (libs/src/gsys/gsys_ModelViews.cpp, with
// ChooseInstanceLod, the visible list, the query blocks, the LOD flush, the arena commit and the occluder sphere test of
// gsys_Occluder.cpp) for the entry emu.py ran (79 or 111) and compares the region after the call (floats within
// tolerance, the rest exact), the result and the hook log (exact, in order) with the engine's.
// The engine-layout objects are used in place in the case's region: the view record, the view and its cameras, the
// occluder, the instances with their view records, resources, load states, model units and LOD parameters, the LOD
// blocks, the visible lists and the arena, the query pool and its blocks, the parameter nodes. Host objects stand in
// for the engine's polymorphic objects (the model, its instance set and query object, the memory pools, the instance's
// LOD buffer, the arena's system queries) and for libs' host-side records (the model's cull parameters, the scene as
// the LOD owner, the read-back set, the cascade context); their virtuals log what the engine's stubs log. The pointers
// the host objects replace in the region are put back after the call.
// Differences from the engine's interface, adapted here:
// - libs reads the calling thread's TLS value from LodGlobals::currentTls: it is the engine's first os_get_tls_value
//   return for the LOD's slot, and those calls are dropped from the engine's log;
// - the instances' uniform blocks (+0x10) are host objects loaded from the guest's (agl::ShaderStorageBlock, whose
//   GetAlignment logs the engine's alignment stub unless the vfunc is one of the image's two), +0x10 put back after;
// The scene's LOD functions (gsys::SceneLodSettings::SelectLod / CalcLod) log the engine's owner stubs when the guest's
// vtable slot is not the scene's.
// The occluder's projection modes 1 / 2 call gsys::CalcOccluderRectMode1 / 2 (gsys_OccluderRect.cpp, not linked here), which log the
// engine's stubs and write the rectangle they wrote.
// Build and run: LIBS=1 hr/port/tests/run.sh cull_instances_view_e79 [seed] (or _e111)
#include <sys/mman.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

#include "gsys/gsys_ModelViews.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uint64_t kD = 0x10000000, kRegion = 0x40000;
// the layout (emu.py)
constexpr uint64_t MODEL = kD + 0x0, BLOCKS = kD + 0xe200, POOL = kD + 0xe000, ARENA = kD + 0x6900;
constexpr uint64_t MEMBER = kD + 0xbd00, DEVICE = kD + 0xf300, LIVE = kD + 0x18000, FRAME = kD + 0x19000;
constexpr uint64_t TLSR = kD + 0x1f800, TLSS = kD + 0x1f900;
enum : uint32_t { S_GATE, S_ADJ, S_QCOUNT, S_QOBJ, S_OWNER0, S_OWNER1, S_CAST, S_ALIGN, S_FLAGS, S_INVAL, S_FLUSH,
                  S_FIN, S_DEV, S_DEF, S_STOR, S_INIT, S_TLS, S_CORE, S_RECT1, S_RECT2 };
const char* const kName[] = {"gate", "adjust", "qcount", "qobj", "owner0", "owner1", "cast", "align", "flags",
                             "inval", "flush", "fin", "dev", "def", "stor", "init", "tls", "core", "rect1", "rect2"};
constexpr uint64_t kDefaultAlign = 0x8002a580, kFieldAlign = 0x80365940, kGateOne = 0x800a8770;
constexpr uint64_t kQcountDefault = 0x80517330, kQobjDefault = 0x80517340;
constexpr uint64_t kSceneVf0 = 0x831f48b0, kSceneVf1 = 0x831f4d80, kParamType = 0x84e5d9b0;

/// Whether two words are the same value: floats within libs_compare's tolerance, the region's addresses exactly (read
/// as floats they are all tiny)
bool SameWord(uint32_t a, uint32_t b) {
    auto isAddress = [](uint32_t w) { return w >= kD && w < kD + kRegion; };
    if (isAddress(a) || isAddress(b)) return a == b;
    return libs_compare::near(a, b);
}

template <class T>
T get(uint64_t a) {
    T v;
    std::memcpy(&v, (const void*)(uintptr_t)a, sizeof v);
    return v;
}
template <class T>
void put(uint64_t a, T v) {
    std::memcpy((void*)(uintptr_t)a, &v, sizeof v);
}
template <class T>
T* at(uint64_t a) {
    return reinterpret_cast<T*>((uintptr_t)a);
}
uint64_t addr(const void* p) { return (uint64_t)(uintptr_t)p; }
uint64_t bits(const void* p, size_t n = 8) {
    uint64_t v = 0;
    std::memcpy(&v, p, n);
    return v;
}

// ---- the hook log ----
struct Log {
    uint32_t id;
    uint64_t a[12];
    uint64_t r;
    uint64_t out[2];
};
std::vector<Log> g_elog, g_llog;
size_t g_at;
bool g_bad;

/// Whether the region's word is a float the function computes (every other word is compared exactly): the culling state's
/// sphere and the draw records' LOD distance and scale
bool IsComputedFloat(size_t o) {
    if (o >= 0x91c && o < 0x92c) return true;
    return o >= 0x3000 && o < 0x4000 && (o % 0x40 == 0xc || o % 0x40 == 0x10);
}

/// The arguments of a call equal the engine's: exactly, except the view-space sphere words libs computes (the occluder
/// rectangle functions' centre, after the projection address), which are floats within libs_compare's tolerance
bool same_args(uint32_t id, const uint64_t* want, const uint64_t* got) {
    if (id != S_RECT1 && id != S_RECT2) return std::memcmp(want, got, 12 * sizeof *want) == 0;
    if (want[0] != got[0]) return false;
    for (int i = 1; i < 12; i++)
        for (int h = 0; h < 2; h++) {
            const uint32_t a = (uint32_t)(want[i] >> (32 * h)), b = (uint32_t)(got[i] >> (32 * h));
            if (a != b && !SameWord(b, a)) return false;
        }
    return true;
}

const Log& call(uint32_t id, std::initializer_list<uint64_t> args) {
    static Log none{};
    Log e{};
    e.id = id;
    size_t i = 0;
    for (uint64_t v : args) e.a[i++] = v;
    g_llog.push_back(e);
    if (g_at >= g_elog.size()) {
        g_bad = true;
        return none;
    }
    const Log& x = g_elog[g_at++];
    if (x.id != id || !same_args(id, x.a, e.a)) {
        g_bad = true;   // a call the engine did not make: no return of another call's (a count could run away)
        return none;
    }
    g_llog.back().r = x.r;
    return x;
}

// ---- the host objects ----
/// A memory pool of the case: a host copy of the engine's agl::detail::MemoryPool whose heap pointer is a host heap
/// with the guest heap's storage; the NVN procs on it (gsys::GetMemoryPoolFlags etc. below) log its guest address.
struct HostPool {
    uint64_t guest = 0;
    agl::detail::MemoryPool pool;
    agl::detail::MemoryPoolHeap heap;
};
std::deque<HostPool> g_pools;

const agl::detail::MemoryPool* load_pool(uint64_t a) {
    if (!a) return nullptr;
    for (HostPool& p : g_pools)
        if (p.guest == a) return &p.pool;
    HostPool& p = g_pools.emplace_back();
    p.guest = a;
    std::memcpy(&p.pool, at<void>(a), sizeof p.pool);
    const uint64_t b = get<uint64_t>(a + 0x110);
    if (b) put<uint64_t>(addr(&p.heap) + 0x18, get<uint64_t>(b + 0x18));
    put<uint64_t>(addr(&p.pool) + 0x110, b ? addr(&p.heap) : 0);
    return &p.pool;
}
uint64_t pool_guest(const agl::detail::MemoryPool* p) {
    if (!p) return 0;
    for (const HostPool& q : g_pools)
        if (&q.pool == p) return q.guest;
    return ~0ull;
}

struct LogBlock final : agl::ShaderStorageBlock {
    uint64_t guest = 0, alignmentFn = 0;
    u32 GetAlignment() const override {
        if (alignmentFn == kFieldAlign) return GetStorageAlignment();   // the image's code, not a stub
        if (alignmentFn == kDefaultAlign) return 0x100;
        return (u32)call(S_ALIGN, {guest}).r;
    }
};

/// The guest's uniform block at ba as a host LogBlock
void load_block(LogBlock& b, uint64_t ba) {
    b.guest = ba;
    b.alignmentFn = get<uint64_t>(get<uint64_t>(ba) + 0x28);
    b.SetCpuAddress(at<u8>(get<uint64_t>(ba + 0x18)));
    b.SetMemoryPoolOffset(get<uint64_t>(ba + 0x20));
    b.SetMemoryPool(load_pool(get<uint64_t>(ba + 0x30)));
    b.SetSize(get<uint32_t>(ba + 0x40));
    b.SetElementCount(get<uint16_t>(ba + 0x48));
    b.SetCopies(get<uint8_t>(ba + 0x4a));
    b.SetBaseAddress(get<uint64_t>(ba + 0x80));
    b.SetAlignment(get<uint32_t>(ba + 0x88));
}

struct LogArena final : gsys::ArenaGlobals {
    u64 GetTlsValue(u32 slot) const override { return call(S_TLS, {slot}).r; }
    s32 GetCurrentCoreNumber() const override { return (s32)call(S_CORE, {}).r; }
};

}  // namespace

// The occluder's projection modes 1 / 2: the engine's functions are stubs in emu.py that log their arguments and
// write a random rectangle; the same here
namespace gsys {
void CalcOccluderRectMode1(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& v, f32) {
    const Log& e = call(S_RECT1, {addr(&proj), bits(&v.x), bits(&v.z, 4)});
    std::memcpy(&rect, e.out, 16);
}
void CalcOccluderRectMode2(const GridProjSetup& proj, OccluderRect& rect, const nn::util::Float3& v, const nn::util::Float3& r) {
    const Log& e = call(S_RECT2, {addr(&proj), bits(&v.x), bits(&v.z, 4), bits(&r.x), bits(&r.z, 4)});
    std::memcpy(&rect, e.out, 16);
}
}  // namespace gsys

namespace {

/// The host's model stands for the guest's in the arguments the stubs log
const void* g_model = nullptr;
uint64_t Subject(const void* p) { return p && p == g_model ? MODEL : addr(p); }

/// The scene as the LOD owner: its LOD functions log what the engine's owner stubs log when they are not the scene's
struct HostScene final : gsys::SceneLodSettings {
    uint64_t guest = 0, lod0 = kSceneVf0, lod1 = kSceneVf1;
    s32 Call(uint32_t id, gsys::InstanceViewRecord& rec, const gsys::LodQuery& q) const {
        return (s32)call(id, {guest, addr(&rec), addr(q.pLodTable), addr(q.pCamera), q.pSphere ? bits(q.pSphere) : 0,
                              q.pSphere ? bits(q.pSphere + 2) : 0, guest, (uint64_t)q.viewIndex | (uint64_t)q.occluderBits << 32,
                              (uint64_t)(uint32_t)q.minLod | (uint64_t)(uint32_t)q.lodCount << 32, bits(&q.viewDepthLimit, 4),
                              Subject(q.pSubject), q.subjectIsInstance}).r;
    }
    s32 CalcLod(gsys::InstanceViewRecord& rec, const gsys::LodQuery& q, const gsys::LodGlobals& g) const override {
        if (lod0 != kSceneVf0) return Call(S_OWNER0, rec, q);
        return SceneLodSettings::CalcLod(rec, q, g);
    }
    s32 SelectLod(gsys::InstanceViewRecord& rec, const gsys::LodQuery& q, const gsys::LodGlobals& g) const override {
        if (lod1 != kSceneVf1) return Call(S_OWNER1, rec, q);
        return SceneLodSettings::SelectLod(rec, q, g);
    }
};

struct HostModel final : gsys::ModelUnit {
    uint64_t guest = 0;
    bool HasListeners() const override {
        if (get<uint64_t>(get<uint64_t>(guest + 0x90) + 0x10) == kGateOne) return true;
        return call(S_GATE, {guest + 0x90}).r & 1;
    }
    void Invoke(gsys::ModelEvent& q) const override {
        const Log& e = call(S_ADJ, {guest + 0x90, (uint64_t)q.kind | (uint64_t)(uint32_t)q.viewIndex << 32, q.pModel ? MODEL : 0,
                                    addr(q.pInstance), q.unk18, addr(q.pCamera), addr(q.pBoxMin), addr(q.pBoxMax), bits(q.pSphere),
                                    bits(q.pSphere + 2)});
        std::memcpy(q.pSphere, e.out, 16);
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
};

const agl::utl::ParameterNode* CastParam(const void* pObject, const agl::utl::ParameterTypeId& type) {
    return at<const agl::utl::ParameterNode>(call(S_CAST, {addr(pObject), addr(type.pId)}).r);
}

/// The region's screen sizes and depths: an instance's view records, the LOD blocks' records, the view record
bool IsDepthField(size_t o) {
    if (o >= 0x3000 && o < 0x4000) return (o - 0x3000) % 0x40 == 0xc || (o - 0x3000) % 0x40 == 0x10;
    if (o >= 0x1000 && o < 0x2000) return o % 0x100 == 0x5c || o % 0x100 == 0x60;
    if (o >= 0x900 && o < 0x938) return o == 0x91c || o == 0x928;
    if (o >= 0x3bb00 && o < 0x3bc00) return (o - 0x3bb00) % 0x38 == 0x1c || (o - 0x3bb00) % 0x38 == 0x28;
    return false;
}
/// Two subnormal floats (or zero) of the same sign a few units apart in one of those fields: libs_compare reads a
/// non-zero subnormal as an integer; the fields reach the subnormal range on the cases' denormal inputs.
bool NearSubnormal(size_t o, uint32_t a, uint32_t b) {
    if (!IsDepthField(o) || ((a | b) & 0x7f800000u) != 0 || ((a ^ b) & 0x80000000u) != 0) return false;
    const uint32_t x = a & 0x7fffffu, y = b & 0x7fffffu;
    return (x > y ? x - y : y - x) <= 4;
}

struct Seg {
    uint32_t off;
    std::vector<uint8_t> b;
};

struct Case {
    uint64_t args[6];
    uint8_t ownerless;
    uint32_t arena_tls;
    std::vector<Seg> before, after;
    uint64_t x0;
    std::vector<Log> log;
};

enum class Outcome { kSame, kInexact, kDiffer, kSkipped };

Outcome run_case(const Case& k, uint32_t entry, bool print, size_t c) {
    static_assert(sizeof(gsys::ModelVisibleList) == 0x10 && sizeof(gsys::ModelVisibleEntry) == 0x28 &&
                  sizeof(gsys::CullArenaSlot) == 0x18);
    uint8_t* data = at<uint8_t>(kD);
    std::memset(data, 0, kRegion);
    for (const Seg& s : k.before) std::memcpy(data + s.off, s.b.data(), s.b.size());
    static std::vector<uint8_t> expect(kRegion);
    std::memcpy(expect.data(), data, kRegion);
    for (const Seg& s : k.after) std::memcpy(expect.data() + s.off, s.b.data(), s.b.size());

    // the engine's log without the LOD's TLS reads (libs takes the value from LodGlobals::currentTls)
    const uint32_t lodTlsSlot = get<uint32_t>(TLSS + 0x48);
    gsys::LodGlobals lg;
    g_elog.clear();
    bool haveTls = false;
    for (const Log& e : k.log) {
        if (e.id == S_TLS && e.a[0] == lodTlsSlot) {
            if (lodTlsSlot == k.arena_tls) return Outcome::kSkipped;   // the arena's reads are not told apart
            if (haveTls && e.r != lg.currentTls) return Outcome::kSkipped;
            lg.currentTls = e.r, haveTls = true;
            continue;
        }
        g_elog.push_back(e);
    }
    g_llog.clear(), g_at = 0, g_bad = false;
    g_pools.clear();

    const uint64_t m = k.args[0];
    // the model
    HostModel model;
    model.guest = m;
    model.state = get<uint16_t>(m + 0x12);
    model.lodCount = get<uint8_t>(m + 0x17);
    gsys::PassMaterialSet modelParams;   // [m+0x38]: the camera index
    modelParams.cameraIndex = get<uint8_t>(get<uint64_t>(m + 0x38) + 0x22);
    model.pMaterialSet = &modelParams;
    model.pLodBlocks = at<gsys::ModelLodBlock>(get<uint64_t>(m + 0x40));
    const uint64_t is = get<uint64_t>(m + 0x48);
    struct HostSet final : gsys::ModelInstanceSet {} set;
    set.ppInstances = at<gsys::ModelInstance*>(get<uint64_t>(is + 0x10));
    set.liveEnd = get<uint16_t>(is + 0x24);
    set.viewCount = get<uint32_t>(is + 0x30);
    set.pVisibleLists = at<gsys::ModelVisibleList>(get<uint64_t>(is + 0x38));
    model.pInstanceSet = &set;
    HostScene scene;
    const uint64_t S = get<uint64_t>(m + 0x88);
    if (S) {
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

    // the view record in place; its model parameters on the host
    const uint64_t r = k.args[1];
    gsys::ModelViewRecord& rec = *at<gsys::ModelViewRecord>(r);
    const uint64_t mp = get<uint64_t>(r + 8);
    gsys::PassMaterialSet recParams;
    recParams.cameraIndex = get<uint8_t>(mp + 0x22);
    recParams.lodBias = get<uint8_t>(mp + 0x23);
    recParams.summary = get<uint32_t>(mp + 0x24);
    recParams.cullBits = get<uint32_t>(mp + 0x2c);
    recParams.layerMask = get<uint8_t>(mp + 0x31);
    rec.pMaterialSet = &recParams;

    // the instances' uniform blocks (+0x10) on the host; the conditional blocks' and query blocks' memory pools
    std::vector<uint64_t> instances;
    for (uint32_t i = 0; i < set.liveEnd; i++) instances.push_back(get<uint64_t>(get<uint64_t>(is + 0x10) + 8 * i));
    std::sort(instances.begin(), instances.end());
    instances.erase(std::unique(instances.begin(), instances.end()), instances.end());
    std::vector<LogBlock> blocks(instances.size());
    std::vector<uint64_t> saved10(instances.size());
    for (size_t i = 0; i < instances.size(); i++) {
        const uint64_t ia = instances[i], ba = get<uint64_t>(ia + 0x10);
        saved10[i] = ba;
        if (!ba) continue;
        load_block(blocks[i], ba);
        put<uint64_t>(ia + 0x10, addr(&blocks[i]));
    }
    gsys::QueryPool& pool = *at<gsys::QueryPool>(POOL);
    const uint64_t poolMemory = get<uint64_t>(POOL + 0x38);
    put(POOL + 0x38, addr(load_pool(poolMemory)));   // QueryPool::reportMemory's pool
    uint64_t blockMemory[8];
    for (int i = 0; i < 8; i++) {
        blockMemory[i] = get<uint64_t>(BLOCKS + 0x80 * i + 0x40);
        put<uint64_t>(BLOCKS + 0x80 * i + 0x40, addr(load_pool(blockMemory[i])));
    }

    // K: the read-back records and the cascade context
    const uint64_t K = k.args[3];
    gsys::ReadbackSet readback;
    readback.recordCount = get<uint32_t>(K + 0x130);
    static gsys::ReadbackQueue queues[3][4];
    static gsys::ReadbackEntry entries[3][4][16];
    std::vector<gsys::ReadbackRecord> records;
    const uint64_t recs = get<uint64_t>(K + 0x138);
    const uint32_t nrec = readback.recordCount ? readback.recordCount : 1;
    if (nrec > 3) std::exit(2);
    const gsys::ModelInstance* const kNoSubject = at<const gsys::ModelInstance>(1);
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
    readback.pRecords = records.data();
    gsys::ShadowCullContext cascades;
    const uint64_t C = K + 0xae0;
    cascades.setCount = get<uint32_t>(C + 0x278);
    const uint64_t sets = get<uint64_t>(C + 0x280);
    static gsys::ShadowCascadePlanes planes[2][4];
    gsys::SunShadowCullSet cascadeSets[2];
    for (int i = 0; i < 2; i++) {
        const uint64_t a = sets + 0x15d0 * i;
        cascadeSets[i].cascadeCount = get<int32_t>(a + 0x250);
        cascadeSets[i].planesCount = get<uint32_t>(a + 0x388);
        const uint64_t pl = get<uint64_t>(a + 0x390);
        for (int e = 0; e < 4; e++) std::memcpy(&planes[i][e], at<void>(pl + 0x628 * e + 0x490), sizeof planes[i][e]);
        cascadeSets[i].pCascadePlanes = planes[i];
    }
    cascades.pSets = cascadeSets;
    cascades.pSkipLimits = at<const gsys::CascadeSkipLimit>(C + 0x2a8);

    const uint32_t frame = get<uint32_t>(FRAME + 0xc);
    gsys::QueryAllocGlobals alloc;
    alloc.device = get<uint64_t>(DEVICE + 0x170);
    alloc.pLiveBuffers = at<uint32_t>(LIVE + 0xd34);
    alloc.frame = frame;
    lg.ownerlessDistanceRule = k.ownerless;
    lg.loaderTlsLow = get<uint64_t>(TLSR + 0x98);
    lg.loaderTlsHigh = get<uint64_t>(TLSR + 0xa0);
    lg.paramType.pId = at<const void>(kParamType);
    lg.paramCast = &CastParam;
    LogArena arena;
    arena.pSlots = at<gsys::CullArenaSlot>(ARENA);
    arena.coreTlsSlot = k.arena_tls;
    gsys::ModelInstanceCullGlobals cg;
    const int32_t arenaIndex = (int32_t)k.args[5];
    cg.pArenaCursor = at<gsys::ModelVisibleEntry>(get<uint64_t>(ARENA + 0x18 * (int64_t)arenaIndex + 0x10));
    cg.frameParity = frame;
    cg.lodFlush.lodMemberOffset = get<uint32_t>(get<uint64_t>(get<uint64_t>(MEMBER + 0xa0)) + 0x64);
    cg.pArena = &arena;
    gsys::QueryGlobals qg;
    qg.frame = frame;
    qg.pPool = &pool;
    qg.pAlloc = &alloc;
    gsys::ModelInstanceCullArgs a;
    a.pModel = &model;
    a.pRecord = &rec;
    a.count = (int32_t)k.args[2];
    a.pReadback = &readback;
    a.pCascades = &cascades;
    a.flags = (uint32_t)k.args[4];
    a.arena = arenaIndex;

    const uint32_t res = gsys::CallModelInstancesView(entry, a, lg, cg, qg);

    // the host objects' pointers back to the guest's
    put(r + 8, mp);
    for (size_t i = 0; i < instances.size(); i++) put(instances[i] + 0x10, saved10[i]);
    // (the visible entries copy the instance's block pointer: the host blocks' addresses back to the guest's)
    for (uint64_t a = kD; a + 8 <= kD + kRegion; a += 8) {
        const uint64_t w = get<uint64_t>(a);
        for (size_t i = 0; i < instances.size(); i++)
            if (saved10[i] && w == addr(&blocks[i])) put(a, saved10[i]);
    }
    put(POOL + 0x38, poolMemory);
    for (int i = 0; i < 8; i++) {
        const agl::detail::MemoryPool* p = at<gsys::QueryBlock>(BLOCKS + 0x80 * i)->pMemory;
        put(BLOCKS + 0x80 * i + 0x40, pool_guest(p));
    }
    for (uint32_t i = 0; i < nrec; i++)
        for (int q = 0; q < 4; q++) {
            const uint64_t qa = recs + 0x5548 * (uint64_t)i + 0x54e8 + 0x18 * q;
            const gsys::ReadbackQueue& Q = queues[i][q];
            put(qa, Q.capacity);
            put(qa + 0x10, Q.counter);
            const uint64_t ea = get<uint64_t>(qa + 8);
            for (size_t j = 0; j < 16; j++) {
                const gsys::ReadbackEntry& e = entries[i][q][j];
                if (e.pSubject == kNoSubject) continue;
                put(ea + 0x10 * j, e.kind);
                put(ea + 0x10 * j + 8, addr(e.pSubject));
            }
        }

    const bool logSame = !g_bad && g_at == g_elog.size();
    const bool resSame = res == k.x0;
    int cmp = 0;
    size_t first = kRegion;
    for (size_t o = 0; o + 4 <= kRegion; o += 4) {
        uint32_t g, w;
        std::memcpy(&g, data + o, 4), std::memcpy(&w, expect.data() + o, 4);
        if (g == w) continue;
        if (IsComputedFloat(o) && (SameWord(g, w) || NearSubnormal(o, g, w))) {
            cmp = std::max(cmp, 1);
            continue;
        }
        if (first == kRegion) first = o;
        cmp = 2;
    }
    if (logSame && resSame && cmp < 2) return cmp ? Outcome::kInexact : Outcome::kSame;
    if (print) {
        std::printf("case %zu: x0 %llx libs %x; log %zu (matched %zu) / libs %zu", c, (unsigned long long)k.x0, res,
                    g_elog.size(), g_at, g_llog.size());
        if (first < kRegion) std::printf("; region +%#zx", first);
        std::printf("\n");
        for (size_t o = first, shown = 0; o < kRegion && shown < 6; o += 4) {
            uint32_t g, w;
            std::memcpy(&g, data + o, 4), std::memcpy(&w, expect.data() + o, 4);
            if (g == w || (IsComputedFloat(o) && (SameWord(g, w) || NearSubnormal(o, g, w)))) continue;
            shown++;
            std::printf("  +%#zx libs %08x engine %08x\n", o, g, w);
        }
        for (size_t i = 0; i < std::max(g_elog.size(), g_llog.size()) && i < 40; i++) {
            auto pr = [](const char* w, const std::vector<Log>& L, size_t i) {
                if (i >= L.size()) return;
                std::printf("  %s %-6s", w, kName[L[i].id]);
                for (int j = 0; j < 10; j++) std::printf(" %llx", (unsigned long long)L[i].a[j]);
                std::printf("\n");
            };
            if (i < g_elog.size() && i < g_llog.size() && g_elog[i].id == g_llog[i].id &&
                !std::memcmp(g_elog[i].a, g_llog[i].a, 96))
                continue;
            pr("engine", g_elog, i);
            pr("libs  ", g_llog, i);
        }
    }
    return Outcome::kDiffer;
}

}  // namespace

// the report buffer's engine functions
void gsys::FinalizeQueryBuffer(gsys::QueryBlock& b) { call(S_FIN, {addr(&b) + 0x50}); }
u32 gsys::GetMemoryPoolFlags(const agl::detail::MemoryPool& p) { return (u32)call(S_FLAGS, {pool_guest(&p)}).r; }
void gsys::FlushMappedRange(const agl::detail::MemoryPool& p, u64 o, u64 s) { call(S_FLUSH, {pool_guest(&p), o, s}); }
void gsys::InvalidateMappedRange(const agl::detail::MemoryPool& p, u64 o, u64 s) { call(S_INVAL, {pool_guest(&p), o, s}); }
void gsys::InitializeQueryBuffer(gsys::QueryBlock& b, u64 device, const agl::detail::MemoryPool* pMemory, u64 offset,
                                 u32 size) {
    call(S_DEV, {device});
    call(S_DEF, {});
    call(S_STOR, {pool_guest(pMemory), offset, size});
    call(S_INIT, {addr(&b) + 0x50});
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    uint8_t* data = at<uint8_t>(kD);
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        (void*)data) {
        std::perror("mmap");
        return 2;
    }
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
    uint32_t n, entry;
    rd(&n, 4), rd(&entry, 4);
    uint32_t differ = 0, inexact = 0, skipped = 0, compared = 0;
    for (uint32_t c = 0; c < n; c++) {
        Case k;
        rd(k.args, 48), rd(&k.ownerless, 1), rd(&k.arena_tls, 4);
        rd_segs(k.before);
        uint32_t nl;
        rd(&k.x0, 8), rd(&nl, 4);
        k.log.resize(nl);
        for (Log& e : k.log) rd(&e.id, 4), rd(e.a, 96), rd(&e.r, 8), rd(e.out, 16);
        rd_segs(k.after);
        const Outcome o = run_case(k, entry, differ < 10, c);
        if (o == Outcome::kSkipped) {
            skipped++;
            continue;
        }
        compared++;
        if (o == Outcome::kInexact) inexact++;
        if (o == Outcome::kDiffer) differ++;
    }
    std::printf("entry %u: %u skipped (the arena's and the LOD's TLS reads not told apart; at most one case in 10)\n", entry, skipped);
    differ += skipped > (compared + skipped) / 10;
    libs_compare::summary(compared, differ, inexact);
    return differ != 0;
}
