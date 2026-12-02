// The libs/ variant of host.cpp: compares gsys::AllocQueryBlock, ReadQueryResult, FlushInstanceLod and
// CommitCullArena (libs/src/gsys/gsys_ModelViews.cpp) with the engine's query_block_alloc, query_result_read,
// instance_lod_flush and arena_commit from emu.py. The engine-layout objects (the pool and its blocks, the instance,
// the visible list, the arena slots) are used in place in the case's region; the memory pools, the uniform block and the
// arena's TLS / core queries are host objects whose virtuals log the engine's procs, and the report buffer's engine
// functions (gsys::FinalizeQueryBuffer / InitializeQueryBuffer) log theirs. The region after the call (floats within
// tolerance, the rest exact), the result and the proc log (exact, in order) are compared.
// Build and run: LIBS=1 hr/port/tests/run.sh cull_bookkeeping [seed]
#include <sys/mman.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_ModelViews.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t kData = 0x10000000;
constexpr size_t kRegion = 0x10000;
constexpr uint64_t kDefaultAlign = 0x8002a580, kFieldAlign = 0x80365940;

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

enum Proc : uint32_t { kFlags, kInval, kFlush, kFin, kDev, kDef, kStor, kInit, kAlign, kTls, kCore };
const char* const kProcName[] = {"flags", "inval", "flush", "fin", "dev", "def", "stor", "init", "align", "tls",
                                 "core"};

struct Log {
    uint32_t p;
    uint64_t a, b, c;
    bool operator==(const Log& o) const { return p == o.p && a == o.a && b == o.b && c == o.c; }
};
std::vector<Log> g_log;
std::vector<uint64_t> g_ret;
size_t g_next = 0;
uint64_t take() { return g_next < g_ret.size() ? g_ret[g_next++] : 0xdeadbeef; }

/// A memory pool of the case: a host copy of the engine's agl::detail::MemoryPool whose heap pointer is a host heap
/// with the guest heap's storage (outside the region: none); the NVN procs on it log its guest address.
struct HostPool {
    uint64_t guest = 0;
    agl::detail::MemoryPool pool;
    agl::detail::MemoryPoolHeap heap;
};
HostPool g_mp[2];

const agl::detail::MemoryPool* load_mp(int i, uint64_t a) {
    if (!a) return nullptr;
    HostPool& m = g_mp[i];
    m.guest = a;
    std::memcpy(&m.pool, at<void>(a), sizeof m.pool);
    const uint64_t b = get<uint64_t>(a + 0x110);
    put<uint64_t>((uint64_t)(uintptr_t)&m.heap + 0x18, b >= kData && b < kData + kRegion ? get<uint64_t>(b + 0x18) : 0);
    put<uint64_t>((uint64_t)(uintptr_t)&m.pool + 0x110, b ? (uint64_t)(uintptr_t)&m.heap : 0);
    return &m.pool;
}
uint64_t mp_guest(const agl::detail::MemoryPool* p) {
    for (const HostPool& m : g_mp)
        if (p == &m.pool) return m.guest;
    return p ? ~0ull : 0;
}

/// The instance's uniform block (agl::ShaderStorageBlock): GetAlignment logs the engine's alignment stub unless the
/// vfunc is one of the image's two
struct LogBlock final : agl::ShaderStorageBlock {
    uint64_t guest = 0, alignmentFn = 0;
    u32 GetAlignment() const override {
        if (alignmentFn == kFieldAlign) return GetStorageAlignment();   // the image's code, not a stub
        if (alignmentFn == kDefaultAlign) return 0x100;
        g_log.push_back({kAlign, guest, 0, 0});
        return (u32)take();
    }
};

struct LogArena final : gsys::ArenaGlobals {
    u64 GetTlsValue(u32 slot) const override {
        g_log.push_back({kTls, slot, 0, 0});
        return take();
    }
    s32 GetCurrentCoreNumber() const override {
        g_log.push_back({kCore, 0, 0, 0});
        return (s32)take();
    }
};

uint64_t block_guest(const gsys::QueryBlock& b) { return (uint64_t)(uintptr_t)&b; }

uint64_t run_alloc(const uint64_t* args) {
    const uint64_t P = args[0];
    gsys::QueryPool& pool = *at<gsys::QueryPool>(P);
    const uint64_t mp = get<uint64_t>(P + 0x38);
    put<uint64_t>(P + 0x38, (uint64_t)(uintptr_t)load_mp(0, mp));   // QueryPool::reportMemory's pool
    gsys::QueryAllocGlobals g;
    // [[g_84cacc98]] = D+0x1300, [[g_84ca2d60]] = D+0x1400, [g_84e9fc78] = D+0x2200 (emu.py)
    g.device = get<uint64_t>(kData + 0x1300 + 0x170);
    g.pLiveBuffers = at<uint32_t>(kData + 0x1400 + 0xd34);
    g.frame = get<uint32_t>(kData + 0x2200 + 0xc);
    gsys::QueryBlock& B = gsys::AllocQueryBlock(pool, (int32_t)args[1], g);
    put(P + 0x38, mp);   // the host pool back to its guest address
    if (B.pMemory) put(block_guest(B) + 0x40, mp_guest(B.pMemory));
    return block_guest(B);
}

uint64_t run_read(const uint64_t* args) {
    const uint64_t a = args[0];
    gsys::QueryBlock& b = *at<gsys::QueryBlock>(a);
    const uint64_t mem = get<uint64_t>(a + 0x40), src = get<uint64_t>(a + 0x48);
    b.pMemory = load_mp(0, mem);
    agl::GPUMemBlockBase source;   // the block's memory (+0x08) and pool (+0x10)
    if (src) {
        put<uint64_t>((uint64_t)(uintptr_t)&source + 0x08, get<uint64_t>(src + 0x08));
        put<uint64_t>((uint64_t)(uintptr_t)&source + 0x10, (uint64_t)(uintptr_t)load_mp(1, get<uint64_t>(src + 0x10)));
        b.pReportMemory = &source;
    }
    uint64_t res;
    std::memcpy(&res, (const void*)(uintptr_t)args[1], 8);
    const bool r = gsys::ReadQueryResult(b, res, (int32_t)args[2], (int32_t)args[3]);
    std::memcpy((void*)(uintptr_t)args[1], &res, 8);
    put(a + 0x40, mem), put(a + 0x48, src);
    return r;
}

uint64_t run_flush(const uint64_t* args) {
    const uint64_t a = args[0];
    gsys::ModelInstance& inst = *at<gsys::ModelInstance>(a);
    const uint64_t ba = get<uint64_t>(a + 0x10);
    LogBlock b;
    b.guest = ba;
    b.alignmentFn = get<uint64_t>(get<uint64_t>(ba) + 0x28);
    b.SetCpuAddress(at<u8>(get<uint64_t>(ba + 0x18)));
    b.SetMemoryPoolOffset(get<uint64_t>(ba + 0x20));
    b.SetMemoryPool(load_mp(0, get<uint64_t>(ba + 0x30)));
    b.SetSize(get<uint32_t>(ba + 0x40));
    b.SetElementCount(get<uint16_t>(ba + 0x48));
    b.SetCopies(get<uint8_t>(ba + 0x4a));
    b.SetAlignment(get<uint32_t>(ba + 0x88));
    gsys::LodFlushGlobals g;
    g.lodMemberOffset = get<uint32_t>(kData + 0x600 + 0x64);
    gsys::FlushInstanceLod(inst, b, g);
    return 0;
}

uint64_t run_commit(const uint64_t* args) {
    const gsys::ModelVisibleList& list = *at<gsys::ModelVisibleList>(args[0]);
    static_assert(sizeof(gsys::CullArenaSlot) == 0x18 && sizeof(gsys::ModelVisibleList) == 0x10);
    LogArena g;
    g.pSlots = at<gsys::CullArenaSlot>(kData + 0x100);
    g.coreTlsSlot = (uint32_t)args[2];
    gsys::CommitCullArena(list, (int32_t)args[1], g);
    return 0;
}

}  // namespace

// the report buffer's engine functions
void gsys::FinalizeQueryBuffer(gsys::QueryBlock& b) { g_log.push_back({kFin, block_guest(b) + 0x50, 0, 0}); }
u32 gsys::GetMemoryPoolFlags(const agl::detail::MemoryPool& p) {
    g_log.push_back({kFlags, mp_guest(&p), 0, 0});
    return (u32)take();
}
void gsys::FlushMappedRange(const agl::detail::MemoryPool& p, u64 o, u64 s) { g_log.push_back({kFlush, mp_guest(&p), o, s}); }
void gsys::InvalidateMappedRange(const agl::detail::MemoryPool& p, u64 o, u64 s) {
    g_log.push_back({kInval, mp_guest(&p), o, s});
}
void gsys::InitializeQueryBuffer(gsys::QueryBlock& b, u64 device, const agl::detail::MemoryPool* pMemory, u64 offset,
                                 u32 size) {
    g_log.push_back({kDev, device, 0, 0});
    g_log.push_back({kDef, 0, 0, 0});
    g_log.push_back({kStor, mp_guest(pMemory), offset, size});
    g_log.push_back({kInit, block_guest(b) + 0x50, 0, 0});
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    void* data = (void*)kData;
    if (mmap(data, kRegion, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t n, bad = 0, inexact = 0, counts[4] = {}, bads[4] = {};
    rd(&n, 4);
    std::vector<uint32_t> want(kRegion / 4), got(kRegion / 4);
    for (uint32_t c = 0; c < n; c++) {
        uint32_t kind, nret;
        uint64_t args[4];
        rd(&kind, 4);
        rd(args, 32);
        rd(&nret, 4);
        g_log.clear(), g_next = 0;
        g_ret.resize(nret);
        if (nret) rd(g_ret.data(), 8 * nret);
        rd(data, kRegion);
        uint64_t x0;
        uint32_t nlog;
        rd(&x0, 8);
        rd(&nlog, 4);
        std::vector<Log> elog(nlog);
        for (Log& e : elog) rd(&e.p, 4), rd(&e.a, 8), rd(&e.b, 8), rd(&e.c, 8);
        rd(want.data(), kRegion);
        uint64_t r = 0;
        switch (kind) {
        case 0: r = run_alloc(args); break;
        case 1: r = run_read(args); break;
        case 2: r = run_flush(args); break;
        default: r = run_commit(args); break;
        }
        counts[kind & 3]++;
        bool same = (kind == 0 || kind == 1) ? (kind == 1 ? (r == (x0 & 1)) : r == x0) : true;
        same = same && g_log == elog && g_next == g_ret.size();
        std::memcpy(got.data(), data, kRegion);
        const int cmp = libs_compare::compare(got, want);
        if (cmp == 1) inexact++;
        same = same && cmp != 2;
        if (!same) {
            bads[kind & 3]++;
            if (bad++ < 12) {
                size_t first = 0;
                while (first < got.size() && libs_compare::near(got[first], want[first])) first++;
                std::printf("case %u kind %u: x0 %llx libs %llx; log %zu / %zu; ret %zu / %zu; first word diff %zx\n", c,
                            kind, (unsigned long long)x0, (unsigned long long)r, elog.size(), g_log.size(), g_next,
                            g_ret.size(), 4 * first);
                for (size_t i = 0; i < std::max(elog.size(), g_log.size()); i++) {
                    auto pr = [](const char* w, const std::vector<Log>& L, size_t i) {
                        if (i < L.size())
                            std::printf("  %s %s %llx %llx %llx\n", w, kProcName[L[i].p], (unsigned long long)L[i].a,
                                        (unsigned long long)L[i].b, (unsigned long long)L[i].c);
                    };
                    pr("engine", elog, i);
                    pr("libs  ", g_log, i);
                }
            }
        }
    }
    std::printf("by kind (alloc %u, read %u, flush %u, commit %u), failing %u %u %u %u\n", counts[0], counts[1],
                counts[2], counts[3], bads[0], bads[1], bads[2], bads[3]);
    libs_compare::summary(n, bad, inexact);
    return bad != 0;
}
