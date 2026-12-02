// The libs/ variant of host.cpp: runs tera::MaskCacheLookup (libs/src/tera/tera_MaskCache.cpp) with
// tera::ViewMaskBuild (tera_Height.cpp) in place on the region (the drawable's cache, the context, the camera table,
// the stage, the records, gsys::GridOccluder and the cascade system have the engine's layouts) and compares it with
// the engine's block of draw_deformable_model: the entry returned, every chunk of the region (the cache's keys,
// stamps and masks) and the stub calls in order (tera::Thread::GetTlsValue's slot, GetCurrentCoreNumber). The
// arguments are the caller's: the occluder S's view entry (w1, clamped) +0xd0, the deformable list S's, the
// alternate far distance f[P+0x1e0], the workers b[[[g_84eb0cf8]+0x68]+0x240]. A mask that differs is classified as
// terrain_view_mask's host_libs.cpp does (see precull/host_libs.cpp): a knife edge of the build's rounding when
// tera::ViewMaskBuild alone on the engine's arguments gives libs' mask and the fused build or the reciprocal
// estimate's error gives the engine's; counted apart.
// Build and run: LIBS=1 hr/port/tests/run.sh mask_cache [seed]
#include <sys/mman.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gsys/gsys_Occluder.h"
#include "tera/tera_GridMesh.h"
#include "tera/tera_Height.h"
#include "tera/tera_Node.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

template <class T> T at(uint64_t a) { T v; std::memcpy(&v, reinterpret_cast<const void*>(a), sizeof v); return v; }
template <class T> void put(uint64_t a, T v) { std::memcpy(reinterpret_cast<void*>(a), &v, sizeof v); }
template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

struct Chunk {
    uint64_t address;
    std::vector<uint8_t> before, after;
};
using Call = std::array<uint64_t, 12>;

/// One case as emu.py wrote it (the chunks are loaded into the data region)
struct Case {
    uint32_t kind = 0;
    std::vector<Chunk> chunks;
    uint64_t p[16] = {};
    std::vector<Call> calls;
};

bool read_case(FILE* f, Case& c) {
    uint32_t nchunks, ncalls;
    if (!rd(f, c.kind) || !rd(f, nchunks)) return false;
    std::memset(g_data, 0, kDataSize);
    c.chunks.assign(nchunks, {});
    for (Chunk& k : c.chunks) {
        uint32_t len;
        if (!rd(f, k.address) || !rd(f, len) || k.address < kData || k.address + len > kData + kDataSize) return false;
        k.before.resize(len);
        if (std::fread(k.before.data(), 1, len, f) != len) return false;
        std::memcpy(reinterpret_cast<void*>(k.address), k.before.data(), len);
    }
    if (std::fread(c.p, 8, 16, f) != 16 || !rd(f, ncalls)) return false;
    c.calls.assign(ncalls, {});
    for (Call& k : c.calls)
        if (std::fread(k.data(), 8, 12, f) != 12) return false;
    for (Chunk& k : c.chunks) {
        uint8_t changed;
        if (!rd(f, changed)) return false;
        k.after = k.before;
        if (changed && std::fread(k.after.data(), 1, k.after.size(), f) != k.after.size()) return false;
    }
    return true;
}

/// The calls of the given kinds, in order
std::vector<Call> calls_of(const std::vector<Call>& calls, std::initializer_list<uint64_t> kinds) {
    std::vector<Call> r;
    for (const Call& c : calls)
        for (uint64_t k : kinds)
            if (c[0] == k) r.push_back(c);
    return r;
}

/// The first byte of the region that differs from the engine's (-1: none); prints up to 4 words when report
int64_t first_difference(const Case& c, uint32_t i, bool report) {
    int64_t first = -1;
    int shown = 0;
    for (const Chunk& k : c.chunks) {
        const uint8_t* got = reinterpret_cast<const uint8_t*>(k.address);
        for (size_t o = 0; o < k.after.size(); o++) {
            if (got[o] == k.after[o]) continue;
            if (first < 0) first = (int64_t)(k.address + o);
            if (report && shown < 4) {
                std::printf("case %u: [%#llx] engine %02x got %02x\n", i, (unsigned long long)(k.address + o), k.after[o], got[o]);
                shown++;
            }
        }
    }
    return first;
}

}  // namespace

// fused.cpp (terrain_view_mask): libs' tera_Height.cpp with its multiply-adds fused (the knife-edge classifier)
extern "C" void tera_fused_mask_build(unsigned long long* mask, const void* args);

namespace {

/// The engine's occluder tests divide by the reciprocal estimate (frecpe, relative error below 2^-8) where libs
/// divides: run() is tried with the occluder's projection scale off by up to 2^-8 (as terrain_view_mask's host_libs.cpp)
template <class F>
bool estimate_edge(const gsys::GridOccluder* occluder, F run) {
    if (occluder == nullptr) return false;
    auto* o = const_cast<gsys::GridOccluder*>(occluder);
    const float sx = o->currentProj.scaleX, sy = o->currentProj.scaleY;
    bool hit = false;
    for (int k = -64; k <= 64 && !hit; k++) {
        if (k == 0) continue;
        const float f = 1.0f + k * (1.0f / 16384.0f);
        o->currentProj.scaleX = sx * f, o->currentProj.scaleY = sy * f;
        hit = run();
    }
    o->currentProj.scaleX = sx, o->currentProj.scaleY = sy;
    return hit;
}

/// The build call's arguments as tera::ViewMaskArgs (the log: 3, x0..x7, s0, [sp], [sp+8])
tera::ViewMaskArgs build_args(const Call& b, const tera::CascadeSystem* cascades) {
    tera::ViewMaskArgs m{};
    m.deformables = reinterpret_cast<const tera::DeformableList*>(b[2] + 0x2d58);
    m.tera_view = static_cast<uint32_t>(b[3]);
    m.camera_index = static_cast<uint32_t>(b[4]);
    m.camera = reinterpret_cast<const tera::MaskCamera*>(b[5]);
    m.occluder = reinterpret_cast<const gsys::GridOccluder*>(b[6]);
    m.record_count = at<int32_t>(b[7]);
    m.records = reinterpret_cast<tera::Record* const*>(at<uint64_t>(b[7] + 8));
    m.mask_records = static_cast<uint32_t>(b[8]);
    const uint32_t fw = static_cast<uint32_t>(b[9]);
    std::memcpy(&m.far_override, &fw, 4);
    m.cascade_pass = (b[10] & 0xff) != 0;
    m.deformable_group = static_cast<uint32_t>(b[11]);
    m.cascades = cascades;
    return m;
}

/// The engine's mask bytes at address a (0x200 bytes) before / after the call
void case_bytes(const Case& c, uint64_t a, uint8_t* out, bool after) {
    for (const Chunk& k : c.chunks) {
        for (size_t o = 0; o < k.before.size(); o++) {
            const uint64_t x = k.address + o;
            if (x >= a && x < a + 0x200) out[x - a] = after ? k.after[o] : k.before[o];
        }
    }
}

enum class BuildClass { kEqual, kKnifeEdge, kDiffers };

/// One build of the case, after the run: kEqual when libs' mask at x0 is the engine's; kKnifeEdge when it is what
/// tera::ViewMaskBuild gives alone on the engine's arguments (the plumbing is right) and the fused build or the
/// reciprocal estimate gives the engine's (the build's own rounding on a knife edge); else kDiffers.
BuildClass classify_build(const Case& c, const Call& b, const tera::CascadeSystem* cascades) {
    uint8_t engine[0x200] = {}, initial[0x200] = {}, alone[0x200];
    case_bytes(c, b[1], engine, true);
    case_bytes(c, b[1], initial, false);
    uint8_t* got = reinterpret_cast<uint8_t*>(b[1]);
    if (std::memcmp(got, engine, 0x200) == 0) return BuildClass::kEqual;
    const tera::ViewMaskArgs m = build_args(b, cascades);
    std::memcpy(alone, initial, 0x200);
    tera::ViewMaskBuild(reinterpret_cast<u64*>(alone), m);
    if (std::memcmp(alone, got, 0x200) != 0) return BuildClass::kDiffers;
    std::memcpy(alone, initial, 0x200);
    tera_fused_mask_build(reinterpret_cast<unsigned long long*>(alone), &m);
    if (std::memcmp(alone, engine, 0x200) == 0) return BuildClass::kKnifeEdge;
    const bool estimate = estimate_edge(m.occluder, [&] {
        std::memcpy(alone, initial, 0x200);
        tera::ViewMaskBuild(reinterpret_cast<u64*>(alone), m);
        return std::memcmp(alone, engine, 0x200) == 0;
    });
    return estimate ? BuildClass::kKnifeEdge : BuildClass::kDiffers;
}

}  // namespace

namespace {

std::vector<Call> g_log;
uint64_t g_tls = 0, g_core = 0;

}  // namespace

namespace tera {
u64 Thread::GetTlsValue(u32 slot) {
    g_log.push_back({4, slot});
    return g_tls;
}
s32 Thread::GetCurrentCoreNumber() {
    g_log.push_back({5});
    return static_cast<s32>(g_core);
}
}  // namespace tera

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data) {
        std::perror("mmap");
        return 2;
    }
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n;
    if (!f || !rd(f, n)) return 2;
    uint32_t bad = 0, edges = 0, builds = 0, hits = 0;
    for (uint32_t i = 0; i < n; i++) {
        Case c;
        if (!read_case(f, c)) return 3;
        const auto* s = reinterpret_cast<const tera::Scene*>(c.p[3]);
        const uint32_t w1 = static_cast<uint32_t>(c.p[1]);
        tera::MaskCacheArgs a;
        a.cache = reinterpret_cast<tera::MaskCache*>(c.p[0] + 0x90);
        a.drawer_view = w1;
        a.ctx = reinterpret_cast<const agl::DrawContext*>(c.p[2]);
        a.cameras = reinterpret_cast<const tera::CameraTable*>(at<uint64_t>(c.p[2] + 0x18));
        a.workers = static_cast<u8>(c.p[12]);
        a.tls_slot = static_cast<u32>(c.p[10]);
        a.deformables = &s->deformables;
        a.occluder = s->views[w1 < static_cast<u32>(s->views.size()) ? static_cast<s32>(w1) : 0].occluder;
        a.stage = reinterpret_cast<const tera::GroundStage*>(c.p[4]);
        a.alt_far = at<float>(c.p[9] + 0x1e0);
        a.cascades = reinterpret_cast<const tera::CascadeSystem*>(c.p[6]);
        g_tls = c.p[7], g_core = c.p[8];
        g_log.clear();
        tera::MaskCacheEntry* got = tera::MaskCacheLookup(a);
        const std::vector<Call> want = calls_of(c.calls, {4, 5});
        const std::vector<Call> bs = calls_of(c.calls, {3});
        builds += bs.size();
        hits += bs.empty();
        bool calls_ok = want.size() == g_log.size();
        for (size_t k = 0; calls_ok && k < want.size(); k++) calls_ok = want[k][0] == g_log[k][0] && want[k][1] == g_log[k][1];
        const bool entry_ok = reinterpret_cast<uint64_t>(got) == c.p[11];
        bool ok = first_difference(c, i, false) < 0, edge = false;
        if (!ok) {
            bool classified = true;
            for (const Call& b : bs) {
                const BuildClass k = classify_build(c, b, a.cascades);
                if (k == BuildClass::kDiffers) classified = false;
                if (k == BuildClass::kKnifeEdge) case_bytes(c, b[1], reinterpret_cast<uint8_t*>(b[1]), true);
            }
            edge = classified && first_difference(c, i, false) < 0;
            if (!edge && bad < 6) first_difference(c, i, true);
        }
        if (!calls_ok && bad < 6) std::printf("case %u: the stub calls differ (engine %zu, libs %zu)\n", i, want.size(), g_log.size());
        if (!entry_ok && bad < 6)
            std::printf("case %u: entry engine %#llx libs %#llx\n", i, (unsigned long long)c.p[11], (unsigned long long)reinterpret_cast<uint64_t>(got));
        if (!calls_ok || !entry_ok || (!ok && !edge)) bad++;
        else if (!ok) edges++;
    }
    std::printf("mask_cache: %u cases, %u differ (%u knife edges of the mask build, degenerate)\n", n, bad, edges);
    std::printf("rebuilt %u, used as cached %u\n", builds, hits);
    return bad ? 1 : 0;
}
