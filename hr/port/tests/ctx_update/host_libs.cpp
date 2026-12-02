// The libs/ variant (the only host: the port, hr/port/foliage/ctx_update.cpp, had none and is retired): compares
// gsys::FoliageCullContext::UpdateCtxBlocks (libs/src/gsys/gsys_Foliage.cpp) with the engine's vegetation_ctx_update
// (emu.py). The case's region is mapped at the emulator's address and used in place (C, the view, the copies and
// UboBindless with their layouts and memory, the scene, the stage parameters and LOD settings, the light lists, the
// singletons at the engine's layouts). The blocks' guest virtual tables are replaced by host classes for the run (the
// default alignment, or the block's +0x44 as emu.py's stub answers) and put back; the engine calls answer as emu.py's
// stubs do (pure functions of the case's bytes, the casts from the case's table), and the logged ones (the update list's
// updates, the pool flushes, gamedata_get_bool, the mutexes) must come in the engine's order with its arguments. Then
// every word of the region (libs_compare: floats within tolerance, integers exact).
// Counted apart, not as differences:
// - wind U: the copies' wind words when there is no wind source (the engine's registers: uninitialised);
// - overflow: a float word where both sides are infinite, NaN or beyond 2^120;
// - cancellation: a word whose two sides differ beyond the tolerance where the engine's fused multiply-adds round a
//   difference of nearly equal products once and libs' plain operations twice: the global parameters' LOD band fades
//   (end^2 - start^2) and the light test's plane distances (a light at a plane: its visibility flips), recognised by
//   the light lists' entries and counts and the band words differing together with a near-zero denominator.
// Build and run: LIBS=1 hr/port/tests/run.sh ctx_update [seed]
#include <sys/mman.h>

#include <bit>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "gsys/gsys_Env.h"
#include "gsys/gsys_Foliage.h"
#include "gsys/gsys_ModelViews.h"
#include "port/tests/libs_compare.h"

// (the test never writes the environment block)
void gsys::RmViewRecord::WriteEnvBlock(s32) { std::abort(); }

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x200000;
uint8_t* const g_region = reinterpret_cast<uint8_t*>(kData);
enum Tag : uint64_t { T_UPDATE = 1, T_FLUSH, T_GETBOOL, T_LOCK, T_UNLOCK, T_UNKNOWN_CAST };

uint64_t A(const void* p) { return reinterpret_cast<uint64_t>(p); }
template <class T> T* P(uint64_t a) { return reinterpret_cast<T*>(a); }
uint64_t q(uint64_t a) { uint64_t v; std::memcpy(&v, P<void>(a), 8); return v; }

struct Header {
    uint64_t C, view, args, system, lodSwitch, flagTable, gameScene, windManager, envValues;
    uint64_t vtUbo, vtUboAlt, vtSsb, vtSsbAlt, vtObject, vtWind, vtFlagObject, envKey, hasSource, typeStage, typeLod;
    uint64_t unused[4];
};
static_assert(sizeof(Header) == 24 * 8);
Header g_h;
gsys::FoliageLodBands g_bands;
std::map<std::pair<uint64_t, uint64_t>, uint64_t> g_casts;
std::vector<std::vector<uint64_t>> g_log;

void log(std::initializer_list<uint64_t> w) { g_log.emplace_back(w); }

class HostUboAlt final : public agl::UniformBlock {
public:
    u32 GetAlignment() const override { return m_BufferSize; }
};
class HostSsbAlt final : public agl::ShaderStorageBlock {
public:
    u32 GetAlignment() const override { return m_BufferSize; }
};
// The global parameters' byte offset of a byte of a copy's data (member 8, vec4s at its stride), or -1
int64_t GlobalParamOffset(const agl::UniformBlock& block, uint64_t rel) {
    static constexpr uint8_t kStrides[0x50] = {
        0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01,
        0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x03, 0x04, 0x04, 0x04,
        0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x08, 0x08, 0x08, 0x04,
        0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c,
        0x0c, 0x0c, 0x0c, 0x0c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
    };
    const agl::UniformBlockMember& m = block.GetLayout()->pMembers[8];
    const bool packed = (block.GetLayoutFlags() & agl::UniformBlock::LayoutFlag_Std430) != 0;
    const uint64_t stride = 4ull * kStrides[m.type * 4u + (packed ? 3u : 2u)];
    if (rel < m.offset || stride == 0) return -1;
    // (the last element written over the byte: elements closer than 16 bytes overlap)
    uint64_t k = (rel - m.offset) / stride;
    if (k > 0x42) k = 0x42;
    const uint64_t lane = rel - m.offset - k * stride;
    if (lane >= 16) return -1;
    return (int64_t)(k * 16 + lane);
}
// ---- the knife edges ----

// A light of the current list as the update sees it: its centre, radius and distance key
struct Light {
    float c[3], r, key;
};
struct LightSel {
    std::vector<int> order, chosen;
};

/// The update's light choice with fused (the engine) or plain (libs) arithmetic: the insertion sort by distance, then
/// the first visible ones up to max
LightSel choose(const gsys::FoliageCullView& v, std::vector<Light> ls, bool fused, bool lines, int max) {
    const auto mad = [&](float a, float b, float c) { return fused ? std::fma(a, b, c) : a * b + c; };
    std::vector<int> idx(ls.size());
    for (size_t i = 0; i < ls.size(); i++) idx[i] = (int)i;
    for (size_t i = 1; i < idx.size(); i++) {
        const float k = ls[idx[i]].key, p = ls[idx[i - 1]].key;
        if (!(p > k)) continue;
        size_t j = i - 1;
        while (j > 0 && k < ls[idx[j - 1]].key) j--;
        const int cur = idx[i];
        for (size_t t = i; t > j; t--) idx[t] = idx[t - 1];
        idx[j] = cur;
    }
    LightSel s;
    s.order = idx;
    for (int i : idx) {
        if ((int)s.chosen.size() >= max) break;
        const Light& l = ls[i];
        const auto& m = v.viewMatrix;
        float p[3];
        p[0] = mad(m.c[2].x, l.c[2], mad(m.c[1].x, l.c[1], mad(m.c[0].x, l.c[0], m.c[3].x)));
        p[1] = mad(m.c[2].y, l.c[2], mad(m.c[1].y, l.c[1], mad(m.c[0].y, l.c[0], m.c[3].y)));
        p[2] = mad(m.c[2].z, l.c[2], mad(m.c[1].z, l.c[1], mad(m.c[0].z, l.c[0], m.c[3].z)));
        const float depth = -p[2];
        if (v.nearDistance - l.r > depth || v.farDistance < depth - l.r) continue;
        bool vis = true;
        for (const auto& pl : v.lightPlanes) {
            const float e = mad(pl.z, p[2], mad(pl.x, p[0], mad(pl.y, p[1], -pl.w)));
            if (!(e < l.r)) vis = false;
        }
        if (vis) s.chosen.push_back(i);
    }
    return s;
}

/// Whether the engine's fused arithmetic and libs' plain arithmetic choose different lights or orders (the lists of
/// the context as before the run); the light nodes' and heads' addresses to excuse
bool light_knife_edge(const gsys::FoliageCullContext& ctx, const gsys::FoliageCullView& v, std::vector<uint64_t>& nodes) {
    bool edge = false;
    for (int lines = 0; lines < 2; lines++) {
        const uint64_t head = lines ? A(&ctx.lineLights[ctx.lineLightListIndex < 2 ? ctx.lineLightListIndex : 0])
                                    : A(&ctx.pointLights[ctx.pointLightListIndex < 2 ? ctx.pointLightListIndex : 0]);
        nodes.push_back(head);
        std::vector<Light> fusedLs, plainLs;
        for (uint64_t n = q(head + 8); n && n != head && fusedLs.size() < 64; n = q(n + 8)) {
            nodes.push_back(n);
            const float* f = P<const float>(n - (lines ? 0x28 : 0x18));
            Light lf, lp;
            float d[3];
            for (int k = 0; k < 3; k++) d[k] = f[k] - (&v.eye.x)[k];
            lf.key = std::fma(d[2], d[2], std::fma(d[1], d[1], d[0] * d[0]));
            lp.key = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            if (lines) {
                float l[3];
                for (int k = 0; k < 3; k++) lf.c[k] = lp.c[k] = (f[3 + k] + f[k]) * 0.5f, l[k] = f[k] - f[3 + k];
                lf.r = std::fma(std::sqrt(std::fma(l[2], l[2], std::fma(l[1], l[1], l[0] * l[0]))), 0.5f, f[6]);
                lp.r = std::sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]) * 0.5f + f[6];
            } else {
                for (int k = 0; k < 3; k++) lf.c[k] = lp.c[k] = f[k];
                lf.r = lp.r = f[3];
            }
            fusedLs.push_back(lf), plainLs.push_back(lp);
        }
        const LightSel a = choose(v, fusedLs, true, lines, lines ? 12 : 8), b = choose(v, plainLs, false, lines, lines ? 12 : 8);
        if (a.order != b.order || a.chosen != b.chosen) edge = true;
    }
    return edge;
}

template <class T> uint64_t vptr_of() {
    alignas(16) static T obj;
    uint64_t v;
    std::memcpy(&v, &obj, 8);
    return v;
}

}  // namespace

const gsys::FoliageSystem& gsys::GetFoliageSystem() { return *P<const FoliageSystem>(g_h.system); }
const gsys::NamedFlagTable& gsys::GetNamedFlagTable() { return *P<const NamedFlagTable>(g_h.flagTable); }
const gsys::FoliageLodSwitch& gsys::GetFoliageLodSwitch() { return *P<const FoliageLodSwitch>(g_h.lodSwitch); }
const gsys::FoliageLodBands& gsys::GetFoliageLodBands() { return g_bands; }
const gsys::FoliageGameScene& gsys::GetFoliageGameScene() { return *P<const FoliageGameScene>(g_h.gameScene); }
const gsys::FoliageWindManager* gsys::GetFoliageWindManager() { return P<const FoliageWindManager>(g_h.windManager); }
const gsys::FoliageEnvValues* gsys::GetFoliageEnvValues() { return P<const FoliageEnvValues>(g_h.envValues); }
const f32* gsys::GetEnvValue(const void* pValue) { return reinterpret_cast<const f32*>(static_cast<const u8*>(pValue) + 0x10); }
u64 gsys::GetCurrentEnvValueKey() { return g_h.envKey; }
const void* gsys::FindEnvValue(const u64* pKey) { return P<const void>(*pKey); }
bool gsys::GetGameDataBool(const NamedFlagTable& table, bool* pOut, u32 hash) {
    log({T_GETBOOL, A(&table), hash});
    const u8 v = reinterpret_cast<const u8*>(&table)[0x30];
    *pOut = (v & 1) != 0;
    return *pOut;
}
bool gsys::FoliageCtxObject::IsReady() const {
    if (A(pVtable) == g_h.vtObject) return true;
    return (reinterpret_cast<const u8*>(this)[8] & 1) != 0;
}
void gsys::FoliageCtxObject::Update(u32 viewIndex) { log({T_UPDATE, A(this), viewIndex}); }
const nn::util::Float4& gsys::FoliageWindSource::GetWind(s32 index) const {
    if (A(pVtable) == g_h.vtWind) return wind[index];
    return *reinterpret_cast<const nn::util::Float4*>(reinterpret_cast<const u8*>(this) + 0x100 + 0x10 * index);
}
s32 gsys::NamedFlagObject::GetReadyCount() const {
    s32 v;
    std::memcpy(&v, reinterpret_cast<const u8*>(this) + 0x30, 4);
    return v;
}
u32 gsys::GetMemoryPoolFlags(const agl::detail::MemoryPool& pool) {
    u32 v;
    std::memcpy(&v, reinterpret_cast<const u8*>(&pool) + 0x108, 4);
    return v;
}
void gsys::FlushMappedRange(const agl::detail::MemoryPool& pool, u64 offset, u64 size) { log({T_FLUSH, A(&pool), offset, size}); }
void nn::os::LockMutex(MutexType* p) { log({T_LOCK, A(p)}); }
void nn::os::UnlockMutex(MutexType* p) { log({T_UNLOCK, A(p)}); }
const void* agl::utl::CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    const uint64_t t = type.pId == &gsys::FoliageStageParamTypeId ? 0 : type.pId == &gsys::FoliageLodSettingTypeId ? 1 : 9;
    const auto it = g_casts.find({A(pObject), t});
    return it == g_casts.end() ? nullptr : P<const void>(it->second);
}
void agl::ShaderProgram::Activate(JobHolder&) const {}
void agl::ShaderProgram::BindTextureSampler(JobHolder&, s32, const TextureSampler&) const {}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    if (mmap(g_region, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_region)
        return std::perror("mmap"), 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    auto rd = [&](void* p, size_t n) { if (n && std::fread(p, n, 1, f) != 1) std::exit(2); };
    uint32_t nanWords = 0;
    const bool debug = std::getenv("CU_DEBUG") != nullptr;
    uint32_t n = 0;
    rd(&n, 4);
    std::vector<uint8_t> want(kDataSize);
    uint32_t bad = 0, inexact = 0, windU = 0, overflow = 0, lights = 0, bands = 0, updates = 0, flushes = 0;
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_region, 0, kDataSize);
        uint32_t chunks = 0;
        rd(&chunks, 4);
        for (uint32_t k = 0; k < chunks; k++) {
            uint64_t a;
            uint32_t len;
            rd(&a, 8), rd(&len, 4), rd(P<void>(a), len);
        }
        rd(&g_h, sizeof g_h);
        rd(&g_bands, sizeof g_bands);
        uint32_t nb = 0;
        rd(&nb, 4);
        std::vector<uint64_t> blocks(nb);
        rd(blocks.data(), 8ull * nb);
        uint32_t nc = 0;
        rd(&nc, 4);
        g_casts.clear();
        for (uint32_t k = 0; k < nc; k++) {
            uint64_t x[3];
            rd(x, sizeof x);
            g_casts[{x[0], x[1]}] = x[2];
        }
        uint32_t nr = 0;
        rd(&nr, 4);
        std::vector<std::pair<uint64_t, uint64_t>> ranges(nr);
        for (auto& r : ranges) rd(&r.first, 8), rd(&r.second, 8);
        uint32_t ne = 0;
        rd(&ne, 4);
        std::vector<std::vector<uint64_t>> engineLog(ne);
        for (auto& e : engineLog) {
            uint64_t tag, len;
            rd(&tag, 8), rd(&len, 8);
            e.resize(len + 1);
            e[0] = tag;
            rd(e.data() + 1, 8 * len);
        }
        std::memcpy(want.data(), g_region, kDataSize);
        uint32_t nd = 0;
        rd(&nd, 4);
        for (uint32_t k = 0; k < nd; k++) {
            uint32_t off, val;
            rd(&off, 4), rd(&val, 4);
            std::memcpy(&want[off], &val, 4);
        }

        // the blocks' host classes for the run
        std::vector<uint64_t> guestVptrs(nb);
        for (uint32_t k = 0; k < nb; k++) {
            const uint64_t g = q(blocks[k]);
            guestVptrs[k] = g;
            const uint64_t h = g == g_h.vtUbo ? vptr_of<agl::UniformBlock>() : g == g_h.vtUboAlt ? vptr_of<HostUboAlt>()
                             : g == g_h.vtSsb ? vptr_of<agl::ShaderStorageBlock>() : vptr_of<HostSsbAlt>();
            std::memcpy(P<void>(blocks[k]), &h, 8);
        }
        g_log.clear();
        auto& context = *P<gsys::FoliageCullContext>(g_h.C);
        std::vector<uint64_t> lightNodes;
        const bool lightEdge = light_knife_edge(context, *P<const gsys::FoliageCullView>(g_h.view), lightNodes);
        context.UpdateCtxBlocks(*P<gsys::FoliageCullView>(g_h.view), *P<gsys::FoliageCtxArg>(g_h.args));
        for (uint32_t k = 0; k < nb; k++) std::memcpy(P<void>(blocks[k]), &guestVptrs[k], 8);

        const char* why = nullptr;
        for (const auto& e : engineLog) {
            if (e[0] == T_UNKNOWN_CAST) why = "the engine cast with an unknown type";
            updates += e[0] == T_UPDATE, flushes += e[0] == T_FLUSH;
        }
        if (!why && g_log != engineLog) why = "calls";
        if (why && debug && g_log != engineLog) {
            for (size_t k = 0; k < std::max(g_log.size(), engineLog.size()); k++) {
                auto show = [](const std::vector<std::vector<uint64_t>>& v, size_t i) {
                    std::string s;
                    if (i < v.size()) for (uint64_t w : v[i]) { char b[24]; std::snprintf(b, sizeof b, "%" PRIx64 " ", w); s += b; }
                    return s;
                };
                if (show(g_log, k) != show(engineLog, k)) {
                    std::printf("  case %u call %zu: libs %s/ engine %s\n", c, k, show(g_log, k).c_str(), show(engineLog, k).c_str());
                    break;
                }
            }
        }
        bool caseInexact = false, caseU = false, caseOverflow = false, caseBand = false, caseLight = false;
        // (the copies' global parameters by address: the G offset of each word; the light nodes)
        std::map<uint64_t, std::pair<uint64_t, int64_t>> gAt;   // word address -> (copy data, G offset)
        const auto isCopy = [&](uint64_t b) { return (q(b) == g_h.vtUbo || q(b) == g_h.vtUboAlt) && b != g_h.C + 0x2a8; };
        for (uint64_t b : blocks) {
            const uint64_t d = q(b + 0x18);
            if (!d || !isCopy(b)) continue;
            uint32_t size;
            std::memcpy(&size, P<void>(b + 0x40), 4);
            for (uint64_t r = 0; r < size; r += 4) {
                const int64_t g = GlobalParamOffset(*P<const agl::UniformBlock>(b), r);
                if (g >= 0) gAt[d + r] = {d + r - (uint64_t)(g & 7), g};
            }
        }
        // (the sun dots: a product past the float range makes libs' sum inf - inf = NaN where the engine's fused sum
        // stays infinite (negative: 0))
        std::vector<uint64_t> sunDots;
        for (uint64_t b : blocks)
            if (q(b + 0x18) && isCopy(b)) sunDots.push_back(q(b + 0x18) + P<const agl::UniformBlock>(b)->GetLayout()->pMembers[11].offset);
        const auto isSunDotOverflow = [&](uint64_t at, uint32_t libs, uint32_t engine) {
            if (!std::isnan(std::bit_cast<float>(libs)) || std::isnan(std::bit_cast<float>(engine))) return false;
            for (uint64_t d : sunDots)
                if (at >= d && at < d + 16) return true;
            return false;
        };
        const auto isLightWord = [&](uint64_t at) {
            const auto it = gAt.find(at);
            if (it != gAt.end() && it->second.second >= 0x220) return true;
            for (uint64_t nd : lightNodes)
                if (at >= nd - 0x28 && at < nd + 0x18) return true;
            return false;
        };
        // (a band fade {(s * s) * r, r}: the same s both sides, r from a cancelling denominator)
        const auto isBandWord = [&](uint64_t at) {
            const auto it = gAt.find(at);
            if (it == gAt.end()) return false;
            const int64_t g = it->second.second & ~7ll;
            if (!((g >= 0xf0 && g <= 0x108) || g == 0x148)) return false;
            const uint64_t p = it->second.first;
            float e0, e1, l0, l1;
            std::memcpy(&e0, &want[p - kData], 4), std::memcpy(&e1, &want[p + 4 - kData], 4);
            std::memcpy(&l0, g_region + (p - kData), 4), std::memcpy(&l1, g_region + (p + 4 - kData), 4);
            const float re = e0 / e1, rl = l0 / l1;
            if (std::getenv("CU_BANDS"))
                std::printf("  band %a %a / %a %a: %g %g (view +0x38 %a)\n", e0, e1, l0, l1, re, rl, P<gsys::FoliageCullView>(g_h.view)->fovyScale);
            if (!(std::fabs(e1) >= 100.0f || std::fabs(l1) >= 100.0f)) return false;   // (r = a / (end^2 - a) large: cancelling)
            if (std::isinf(e0) && e0 == l0) return true;   // (s infinite: only r to compare)
            return std::fabs(re - rl) <= 1e-4f * std::fmax(std::fabs(re), std::fabs(rl)) || (std::isnan(re) && std::isnan(rl));
        };
        // (the words that are floats: global parameters by their G offset, the copies' members 0 and 11, the light nodes'
        // sphere; every other word is exact)
        // (the global parameters that are a few plain operations, nothing to fuse: equal, or NaN on both sides)
        const auto isComputed = [&](uint64_t at) {
            const auto it = gAt.find(at);
            if (it == gAt.end()) return false;
            const int64_t g = it->second.second;
            return g < 8 || (g >= 0x18 && g < 0x20) || (g >= 0x28 && g < 0x30) || (g >= 0x40 && g < 0x4c) || (g >= 0x50 && g < 0x5c) ||
                   (g >= 0x6c && g < 0x70) || (g >= 0x8c && g < 0x90) || (g >= 0xc0 && g < 0xc8) || (g >= 0xcc && g < 0xd0) ||
                   (g >= 0x11c && g < 0x120) || (g >= 0x130 && g < 0x138);
        };
        const auto isFloatWord = [&](uint64_t at) {
            if (const auto it = gAt.find(at); it != gAt.end()) {
                const int64_t g = it->second.second;
                return (g >= 0x40 && g < 0x4c) || (g >= 0x54 && g < 0x5c) || (g >= 0xf0 && g < 0x110) || (g >= 0x148 && g < 0x150) ||
                       (g >= 0x2c0 && g < 0x440 && (g & 0x1f) == 0xc);
            }
            for (uint64_t b : blocks) {
                const uint64_t d = q(b + 0x18);
                uint32_t size;
                std::memcpy(&size, P<void>(b + 0x40), 4);
                if (!d || !isCopy(b) || at < d || at >= d + size) continue;
                const auto* members = P<const agl::UniformBlock>(b)->GetLayout()->pMembers;
                const uint64_t o = at - d - members[0].offset, o11 = at - d - members[11].offset;
                return o < 0x50 || (o >= 0x60 && o < 0x70) || (o >= 0x80 && o < 0x90) || (o >= 0xc0 && o < 0xd0) || o11 < 0x10;
            }
            for (uint64_t nd : lightNodes)
                if (at >= nd - 0xc && at < nd - 4) return true;
            return false;
        };
        uint32_t ndiff = 0, first = 0;
        for (const auto& r : ranges) {
            for (uint64_t a = r.first; a < r.first + r.second; a += 4) {
                if (a < kData || a + 4 > kData + kDataSize) continue;
                if (std::memcmp(g_region + (a - kData), &want[a - kData], 4) != 0) caseU = true;
                std::memcpy(g_region + (a - kData), &want[a - kData], 4);
            }
        }
        for (uint32_t i = 0; i < kDataSize; i += 4) {
            uint32_t x, y;
            std::memcpy(&x, g_region + i, 4);
            std::memcpy(&y, &want[i], 4);
            if (x == y) continue;
            // (a computed global parameter that is NaN on both sides: its sign is the processor's)
            if (isComputed(kData + i) && std::isnan(std::bit_cast<float>(x)) && std::isnan(std::bit_cast<float>(y))) {
                caseInexact = true, nanWords++;
                continue;
            }
            const bool isFloat = isFloatWord(kData + i);
            if (isFloat && libs_compare::near(x, y)) {
                caseInexact = true;
                continue;
            }
            const auto big = [](uint32_t w) { return ((w >> 23) & 0xff) >= 127 + 120; };
            if ((isFloat && big(x) && big(y)) || isSunDotOverflow(kData + i, x, y)) {
                caseOverflow = true;
                continue;
            }
            if (isBandWord(kData + i)) {
                caseBand = true;
                continue;
            }
            if (lightEdge && isLightWord(kData + i)) {
                caseLight = true;
                continue;
            }
            if (!ndiff++) first = i;
            if (debug && ndiff < 16) {
                const uint64_t at = kData + i;
                uint64_t rel = 0;
                int64_t g = -1;
                for (uint64_t b : blocks) {
                    const uint64_t d = q(b + 0x18);
                    uint32_t size;
                    std::memcpy(&size, P<void>(b + 0x40), 4);
                    if (!d || at < d || at >= d + size || !isCopy(b)) continue;
                    rel = at - d;
                    g = GlobalParamOffset(*P<const agl::UniformBlock>(b), rel);
                }
                std::printf("  case %u %#" PRIx64 " (C +%#" PRIx64 ", copy data +%#" PRIx64 ", G +%#" PRIx64 "): engine %08x libs %08x\n",
                            c, at, at - g_h.C, rel, (uint64_t)g, y, x);
            }
        }
        if (ndiff && !why) why = "memory";
        if (ndiff && std::getenv("CU_LAYOUT")) {
            for (uint64_t b : blocks) {
                if (!isCopy(b)) continue;
                const auto& blk = *P<const agl::UniformBlock>(b);
                std::printf("  layout (flags %#x):", blk.GetLayoutFlags());
                for (int k = 0; k < 14; k++) std::printf(" %d:%#x/%u", k, blk.GetLayout()->pMembers[k].offset, blk.GetLayout()->pMembers[k].type);
                std::printf("\n");
                break;
            }
        }
        if (ndiff && std::getenv("CU_LIGHTS")) {
            const auto& ctxv = *P<const gsys::FoliageCullContext>(g_h.C);
            const uint64_t head = A(&ctxv.lineLights[ctxv.lineLightListIndex < 2 ? ctxv.lineLightListIndex : 0]);
            const auto wq = [&](uint64_t a) { uint64_t v; std::memcpy(&v, &want[a - kData], 8); return v; };
            const auto wf = [&](uint64_t a) { float v; std::memcpy(&v, &want[a - kData], 4); return v; };
            std::printf("  lines libs:  ");
            for (uint64_t nd = q(head + 8); nd != head; nd = q(nd + 8)) std::printf(" %" PRIx64 ":%g", nd, *P<float>(nd - 0xc));
            std::printf("\n  lines engine:");
            for (uint64_t nd = wq(head + 8); nd != head; nd = wq(nd + 8)) std::printf(" %" PRIx64 ":%g", nd, wf(nd - 0xc));
            std::printf("\n");
        }
        if (why) {
            if (bad++ < 12) {
                std::printf("case %u differs: %s", c, why);
                if (ndiff) std::printf(" (%u words, first %#" PRIx64 ")", ndiff, kData + first);
                std::printf("\n");
            }
        } else {
            inexact += caseInexact;
            windU += caseU;
            overflow += caseOverflow;
            bands += caseBand;
            lights += caseLight;
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("NaN on both sides in a computed parameter: %u words\n", nanWords);
    std::printf("counted apart: wind U %u cases, overflow %u, band cancellation %u, light choice (fused distances / "
                "plane tests) %u; engine calls: %u updates, %u flushes\n", windU, overflow, bands, lights, updates, flushes);
    return bad != 0;
}
