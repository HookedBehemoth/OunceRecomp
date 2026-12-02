// The libs/ variant of host.cpp: compares gsys::UpdateSceneEnv (libs/src/gsys/gsys_Env.cpp) with the engine's
// scene_env_procedural_update from emu.py: the engine calls in order with their arguments (the engine's results and
// writes replayed; float arguments within tolerance) and every word of the data region after the call (libs_compare:
// floats within tolerance, integers exact). The region is mapped at emu.py's address and used in place; the image's
// "Dm_SY_Ocarina" literal is mapped at its address. libs computes powf / log10f / memcpy itself: those log entries are
// skipped; the parameter casts are answered from the case's cast table (pure lookups, their count not compared).
// Counted apart, not as differences:
// - byte 7 of the fog records (stack garbage the engine copies; libs writes its own);
// - overflow: a float word or argument where both sides are infinite, NaN or beyond 2^120 (the engine's fused
//   multiply-adds keep a product past the float range finite or turn inf - inf into inf; libs' plain operations not);
// - subnormal: both words below the smallest normal float (libs_compare reads them as integers);
// - cancellation: an item's water fog word (item +0x160..+0x17f) within 1e-5 of its previous value times the blend
//   weight: the blends are differences of nearly equal terms, scaled by a random weight; the engine's fused
//   multiply-adds round them once, libs' plain operations twice.
// Build and run: LIBS=1 hr/port/tests/run.sh env_update [seed]
#include <sys/mman.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <map>
#include <utility>
#include <vector>

#include "gsys/gsys_Env.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_SunShadow.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uint64_t kData = 0x10000000, kDataSize = 0x100000, kLiteral = 0x83cb8b71, kLiteralPage = 0x83cb8000;
uint8_t* const g_data = reinterpret_cast<uint8_t*>(kData);

enum Tag : uint64_t {
    T_CAST = 1, T_VOLFOG, T_FLUID, T_WATER, T_SKY, T_HMAP, T_HMAPB, T_FILTER, T_SEED, T_HASH, T_READY, T_V30, T_V20,
    T_LIGHTS, T_CONSUME, T_EF8, T_VSETUP, T_PH3, T_PH4, T_C10, T_SPLIT, T_D60, T_LOCAL, T_CA8, T_VBLOCKS, T_GATHER,
    T_LOCK, T_UNLOCK, T_SMALL, T_POWF, T_LOG10F, T_MEMCPY
};

struct Entry { uint64_t tag; std::vector<uint64_t> w; };
std::vector<Entry> g_log;
std::vector<uint64_t> g_fog_records;   // the destinations of the engine's 0x74-byte copies (fog records)
std::map<std::pair<uint64_t, uint64_t>, uint64_t> g_casts;   // (object, type) -> the cast's result   // the destinations of the engine's 0x74-byte copies (fog records)
size_t g_pos;
bool g_bad, g_inexact, g_overflow;

/// Words that are compared exactly, whatever their type: small integers, small negative ones, the region's addresses.
/// (The objects lie at random places, so the host does not name the floats' offsets; a flag word or a large integer is
/// still read as a float here.)
bool MayBeFloat(uint32_t w) {
    return !(w > 0 && w < 0x10000) && w < 0xffff0000u && !(w >= 0x10000000 && w < 0x10100000);
}
/// Whether two unequal words may be addresses of the image: multiples of 4, so at least 4 apart
bool MayBeCode(uint32_t a, uint32_t b) {
    const auto image = [](uint32_t w) { return w > 0x80000000u && w < 0x86000000u; };
    return (image(a) || image(b)) && (a > b ? a - b : b - a) >= 4;
}
/// Both words past the float range: infinite, NaN or beyond 2^120 (see the header)
bool Overflow(uint32_t a, uint32_t b) {
    const auto big = [](uint32_t w) { return ((w >> 23) & 0xff) >= 127 + 120; };
    return big(a) && big(b) && MayBeFloat(a) && MayBeFloat(b);
}
/// Both words subnormal or zero
bool Subnormal(uint32_t a, uint32_t b) {
    return ((a >> 23) & 0xff) == 0 && ((b >> 23) & 0xff) == 0 && MayBeFloat(a) && MayBeFloat(b);
}
const char* g_why;
uint64_t g_why_tag;

uint64_t A(const void* p) { return reinterpret_cast<uintptr_t>(p); }
uint32_t fb(float f) { return std::bit_cast<uint32_t>(f); }
float bf(uint64_t b) { return std::bit_cast<float>((uint32_t)b); }
template <class T> T* P(uint64_t a) { return reinterpret_cast<T*>(a); }

/// The next engine call: its tag, its arguments (exact; those in floatMask within tolerance); its words
const uint64_t* next(uint64_t tag, std::initializer_list<uint64_t> args, uint32_t floatMask = 0) {
    static const uint64_t zero[64] = {};
    if (g_pos >= g_log.size() || g_log[g_pos].tag != tag) {
        if (!g_bad) g_why = "call order", g_why_tag = tag;
        g_bad = true;
        return zero;
    }
    const Entry& e = g_log[g_pos++];
    size_t i = 0;
    for (uint64_t a : args) {
        const uint64_t want = i < e.w.size() ? e.w[i] : ~a;
        bool ok = want == a;
        if (!ok && (floatMask >> i & 1) && libs_compare::near((uint32_t)want, (uint32_t)a)) ok = true, g_inexact = true;
        if (!ok && (floatMask >> i & 1) && Overflow((uint32_t)want, (uint32_t)a)) ok = true, g_overflow = true;
        if (!ok) {
            if (!g_bad && std::getenv("EU_DEBUG"))
                std::printf("  tag %lu arg %zu: engine %#lx libs %#lx\n", tag, i, want, a);
            if (!g_bad) g_why = "call arguments", g_why_tag = tag;
            g_bad = true;
        }
        ++i;
    }
    return e.w.data();
}

void set_words(void* dst, const uint64_t* words, int n) {
    for (int i = 0; i < n; i++) {
        const uint32_t v = (uint32_t)words[i];
        std::memcpy(static_cast<uint8_t*>(dst) + 4 * i, &v, 4);
    }
}

template <class T> bool rd(FILE* f, T& v) { return std::fread(&v, sizeof v, 1, f) == 1; }

}  // namespace

namespace agl::utl {
const void* CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    const uint64_t t = type.pId == &gsys::EnvParamTypeId ? 0 : type.pId == &gsys::GameBancParamTypeId ? 1
                     : type.pId == &gsys::ShadowCasterTypeId ? 2 : 0xdead;
    // the casts are pure: answered from the case's table (libs may cast an object more or fewer times than the engine,
    // e.g. the engine fetches the env parameter's water fog list twice)
    // (emu.py's table: the casts it planted; any other cast fails)
    const auto it = g_casts.find({A(pObject), t});
    return it == g_casts.end() ? nullptr : P<const void>(it->second);
}
}  // namespace agl::utl

namespace gsys {
void EnvVolumeFog::Update(RmModelScene* pModelScene, EnvView* pView) {
    next(T_VOLFOG, {A(this), A(pModelScene), A(pView)});
}
void EnvFluid::Update(RmModelScene* pModelScene, EnvView* pView) {
    const uint64_t* e = next(T_FLUID, {A(this), A(pModelScene), A(pView)});
    set_words(gridWords, e + 3, 8);
}
void EnvWaterSurface::Update(RmModelScene* pModelScene, EnvView* pView) {
    const uint64_t* e = next(T_WATER, {A(this), A(pModelScene), A(pView)});
    set_words(&words, e + 3, 4);
}
void RmSkyGround::UpdateAtmosphere(u32 viewIndex, const EnvCameraRecord* pCamera, f32 nearDistance, f32 farDistance) {
    next(T_SKY, {A(this), viewIndex, A(pCamera), fb(nearDistance), fb(farDistance)}, 0x18);
}
void CalcHeightMapParams(f32 y, nn::util::Float4* pParam0, nn::util::Float4* pParam1, const void* pHeightMapParam,
                         u32 layer) {
    const uint64_t* e = next(T_HMAP, {A(pParam0), A(pParam1), A(pHeightMapParam), layer, fb(y)}, 0x10);
    set_words(pParam0, e + 5, 4);
    set_words(pParam1, e + 9, 4);
}
void CalcHeightMapParamsB(f32 y, nn::util::Float4* pParam0, nn::util::Float4* pParam1, const void* pHeightMapParam) {
    const uint64_t* e = next(T_HMAPB, {A(pHeightMapParam), fb(y)}, 0x2);
    set_words(pParam0, e + 2, 4);
    set_words(pParam1, e + 6, 4);
}
u64 CalcMurmurHash64A(const char* pString, u64 seed) {
    return next(T_HASH, {A(pString), seed})[2];
}
bool ResourceReleaseFilter::Accepts(const GameBancParamResource* pResource) const {
    const uint64_t* e = next(T_FILTER, {A(this), A(pResource)});
    if (e[3]) const_cast<GameBancParamResource*>(pResource)->refCount = (u32)e[4];
    return e[2] & 1;
}
u64 GameBancParam::GetNameHashSeed() const {
    return next(T_SEED, {A(this)})[1];
}
s32 NamedFlagObject::GetReadyCount() const {
    return (s32)next(T_READY, {A(this)})[1];
}
f32 EnvShadowCaster::GetUnk30() const {
    return bf(next(T_V30, {A(this)})[1]);
}
f32 EnvShadowCaster::GetUnk20() const {
    return bf(next(T_V20, {A(this)})[1]);
}
void UpdateProceduralLights(const RmScene* pScene, const EnvLights& lights, RmItem& item,
                            u32 viewIndex, const RmGraphicsState*) {
    next(T_LIGHTS, {A(pScene), A(&lights), A(&item.cameraPosition), viewIndex});
}
void VfxGsysState::UpdateViewBlock(u32 viewIndex, const RmViewShadowWords* pLightSet, const EnvView& view, const EnvUpdateGlobals&) {
    next(T_CONSUME, {A(this), viewIndex, A(pLightSet), A(&view)});
}
void UpdateSceneEf8(EnvEf8* pEf8, RmModelScene* pModelScene, EnvView* pView) {
    next(T_EF8, {A(pEf8), 0, A(pModelScene), A(pView)});
}
void EnvView::RefreshSetup(s32 a1, s32 a2, s32 a3, s32 a4, const void* pA5, const void* pA6) {
    next(T_VSETUP, {A(this), (uint64_t)a1, (uint64_t)a2, (uint64_t)a3, (uint64_t)a4, A(pA5), A(pA6)});
}
void UpdateShadowBoxes(RmShadowBoxList* pShadowBoxes, RmModelScene* pModelScene, EnvView* pView) {
    next(T_PH3, {A(pShadowBoxes), A(pModelScene), A(pView)});
}
void UpdateBa0(EnvBa0* pBa0, EnvView* pView, const RmItem::LightAnchor* pLightAnchor, const void* pUnk10,
               const EnvUpdateGlobals&) {
    next(T_PH4, {A(pBa0), A(pView), A(pLightAnchor), A(pUnk10)});
}
void EnvC10::Update(u32 viewIndex) {
    next(T_C10, {A(this), viewIndex});
}
void RmShadowQuality::UpdateSplit(u32 viewIndex, const ViewCamera* pCamera, const GridOccluder* pSplitDepthRange,
                                  RmCascadeRecord* pCascade, EnvB28* pB28) {
    next(T_SPLIT, {A(this), viewIndex, A(pCamera), A(pSplitDepthRange), A(pCascade), A(pB28)});
}
void SunShadowTarget::SyncSampledView() {
    next(T_D60, {A(this)});
}
void LocalShadowManager::Update(EnvView* pView, u32 viewIndex, const ViewCamera* pCamera, const GridOccluder* pSplitDepthRange,
                           const nn::util::Float3& lightPosition, f32 halfDeltaTime, f32 unkEf4) {
    next(T_LOCAL, {A(this), A(pView), viewIndex, A(pCamera), A(pSplitDepthRange), fb(lightPosition.x),
                   fb(lightPosition.y), fb(lightPosition.z), fb(halfDeltaTime), fb(unkEf4)}, 0x3e0);
}
void EnvCa8::Update(u32 viewIndex) {
    next(T_CA8, {A(this), viewIndex});
}
void EnvViewBlocks::Update(EnvView* pView, agl::ShaderStorageBlock* pBa0Unk1c830, agl::ShaderStorageBlock* pBoundingData,
                           const EnvUpdateGlobals&) {
    next(T_VBLOCKS, {A(this), A(pView), A(pBa0Unk1c830), A(pBoundingData)});
}
void GatherEnvLights(EnvBa0* pBa0) {
    next(T_GATHER, {A(pBa0), 0});
}
void RmMutex::Lock() {
    next(T_LOCK, {A(this)});
}
void RmMutex::Unlock() {
    next(T_UNLOCK, {A(this)});
}
}  // namespace gsys
namespace agl {
void ViewFrustumCluster::WriteBlock() {
    next(T_SMALL, {A(this)});
}
}  // namespace agl

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(g_data, kDataSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != g_data)
        return std::perror("mmap"), 2;
    uint8_t* const literalPage = P<uint8_t>(kLiteralPage);
    if (mmap(literalPage, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) !=
        literalPage)
        return std::perror("mmap"), 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    std::vector<uint8_t> want(kDataSize);
    std::vector<uint8_t> before(kDataSize);
    uint32_t n = 0, bad = 0, inexact = 0, garbage = 0, overflow = 0, subnormal = 0, cancellation = 0;
    rd(f, n);
    uint32_t by_phase_bad[8] = {};
    for (uint32_t c = 0; c < n; c++) {
        std::memset(g_data, 0, kDataSize);
        std::memcpy(P<char>(kLiteral), "Dm_SY_Ocarina", 14);
        uint32_t chunks = 0;
        if (!rd(f, chunks)) return 2;
        for (uint32_t k = 0; k < chunks; k++) {
            uint64_t a; uint32_t len;
            rd(f, a), rd(f, len);
            if (len && std::fread(P<void>(a), len, 1, f) != 1) return 2;
        }
        uint64_t S, args, glob[10];
        rd(f, S), rd(f, args);
        if (std::fread(glob, sizeof glob, 1, f) != 1) return 2;
        uint32_t nn = 0;
        rd(f, nn);
        for (uint32_t k = 0; k < nn; k++) { uint64_t x[2]; if (std::fread(x, sizeof x, 1, f) != 1) return 2; }
        uint32_t nc = 0;
        rd(f, nc);
        g_casts.clear();
        for (uint32_t k = 0; k < nc; k++) {
            uint64_t x[3];
            if (std::fread(x, sizeof x, 1, f) != 1) return 2;
            g_casts[{x[0], x[1]}] = x[2];
        }
        uint32_t entries = 0;
        rd(f, entries);
        g_log.clear();
        g_fog_records.clear();
        for (uint32_t k = 0; k < entries; k++) {
            Entry e;
            uint64_t len;
            rd(f, e.tag), rd(f, len);
            e.w.resize(len);
            if (len && std::fread(e.w.data(), 8 * len, 1, f) != 1) return 2;
            if (e.tag == T_MEMCPY && e.w[1] == 0x74) g_fog_records.push_back(e.w[0]);
            if (e.tag == T_CAST || e.tag == T_POWF || e.tag == T_LOG10F || e.tag == T_MEMCPY) continue;
            g_log.push_back(std::move(e));
        }
        std::memcpy(want.data(), g_data, kDataSize);
        std::memcpy(before.data(), g_data, kDataSize);
        uint32_t nd = 0;
        rd(f, nd);
        for (uint32_t k = 0; k < nd; k++) {
            uint32_t off, val;
            rd(f, off), rd(f, val);
            std::memcpy(&want[off], &val, 4);
        }
        g_pos = 0;
        g_bad = false;
        g_inexact = false;
        g_overflow = false;
        g_why = "";

        gsys::EnvUpdateGlobals g;
        g.pPlayer = P<const gsys::EnvPlayer>(glob[0]);
        g.pStageOwner = P<const gsys::StageParamOwner>(glob[1]);
        g.pFlagTable = P<const gsys::NamedFlagTable>(glob[2]);
        g.pE898 = P<const gsys::EnvE898>(glob[3]);
        g.pEvent = P<const gsys::EnvEvent>(glob[4]);
        g.pVfxGsys = P<gsys::VfxGsysState>(glob[5]);
        g.pReleaseQueue = P<gsys::ResourceReleaseQueue>(glob[6]);
        g.pCasterFallback = P<const void>(glob[7]);
        g.pViewSetupA = P<const void>(glob[8]);
        g.pViewSetupB = P<const void>(glob[9]);
        g.pOcarinaEventName = P<const char>(kLiteral);
        const auto& arg = *P<const gsys::EnvUpdateArg>(args);
        const int32_t phase = arg.phase;
        // (the items and the blend weight before the run, for the cancellation class)
        const auto* pScene = P<const gsys::RmScene>(S);
        const uint64_t items = A(pScene->pItems);
        const uint32_t itemCount = pScene->itemCount ? pScene->itemCount : 1;
        const float blendWeight = std::fabs(pScene->blendWeight);
        gsys::UpdateSceneEnv(P<gsys::RmScene>(S), arg, g);
        if (!g_bad && g_pos != g_log.size()) g_bad = true, g_why = "calls missing";

        // byte 7 of a fog record: the engine's stack byte
        bool garbageOnly = false;
        for (uint64_t d : g_fog_records) {
            const uint64_t o = d + 7 - kData;
            if (o < kDataSize && g_data[o] != want[o]) garbageOnly = true, g_data[o] = want[o];
        }
        uint32_t first = 0, ndiff = 0;
        bool sub = false, cancel = false;
        if (!g_bad) {
            for (uint32_t i = 0; i < kDataSize; i += 4) {
                uint32_t a, e;
                std::memcpy(&a, g_data + i, 4);
                std::memcpy(&e, &want[i], 4);
                if (a == e) continue;
                if (MayBeFloat(a) && MayBeFloat(e) && !MayBeCode(a, e) && libs_compare::near(a, e)) {
                    g_inexact = true;
                    continue;
                }
                if (Overflow(a, e)) {
                    g_overflow = true;
                    continue;
                }
                if (Subnormal(a, e)) {
                    sub = true;
                    continue;
                }
                const uint64_t at = kData + i;
                if (at >= items && at < items + uint64_t(itemCount) * 0x8d0 && (at - items) % 0x8d0 >= 0x160 &&
                    (at - items) % 0x8d0 < 0x180) {
                    uint32_t b;
                    std::memcpy(&b, &before[i], 4);
                    const float x = std::bit_cast<float>(a), y = std::bit_cast<float>(e);
                    const float scale = std::fmax(std::fmax(std::fabs(std::bit_cast<float>(b)), std::fabs(x)), std::fabs(y)) *
                                        std::fmax(1.0f, blendWeight);
                    if (std::fabs(x - y) <= 1e-5f * scale) {
                        cancel = true;
                        continue;
                    }
                }
                if (!ndiff++) first = i;
                if (std::getenv("EU_DEBUG") && ndiff < 20) {
                    std::printf("  case %u %#lx (scene +%#lx, item +%#lx, frame +%#lx, view +%#lx): engine %08x libs %08x\n",
                                c, at, at - S, at - items, at - A(arg.pModelScene), at - A(arg.pView), e, a);
                }
            }
            if (ndiff) g_bad = true, g_why = "memory";
        }
        if (g_bad) {
            by_phase_bad[phase >= 0 && phase < 7 ? phase : 7]++;
            if (bad++ < 12) {
                std::printf("case %u (phase %d) differs: %s (tag %lu, entry %zu of %zu)", c, phase, g_why, g_why_tag,
                            g_pos, g_log.size());
                if (ndiff) {
                    uint32_t e, a;
                    std::memcpy(&e, &want[first], 4);
                    std::memcpy(&a, g_data + first, 4);
                    std::printf(" %u words, first %#lx: engine %08x libs %08x", ndiff, kData + first, e, a);
                }
                std::printf("\n");
            }
        } else {
            if (g_inexact) inexact++;
            if (garbageOnly) garbage++;
            if (g_overflow) overflow++;
            if (sub) subnormal++;
            if (cancel) cancellation++;
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("counted apart: fog record byte 7 (the engine's stack garbage) %u cases, overflow %u, subnormal %u, "
                "water fog cancellation %u\n", garbage, overflow, subnormal, cancellation);
    if (bad)
        for (int p = 0; p < 8; p++)
            if (by_phase_bad[p]) std::printf("  phase %d: %u\n", p, by_phase_bad[p]);
    return bad != 0;
}
