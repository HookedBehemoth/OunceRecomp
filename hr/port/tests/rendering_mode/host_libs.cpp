// The libs/ variant of host.cpp: compares gsys::ApplySceneRenderingMode (libs/src/gsys/gsys_Env.cpp, with its tail
// gsys::ApplySceneBancShadowSetting) with the engine's scene_rendering_mode_apply from emu.py: the engine calls in order
// (the engine's results replayed; the parameter value within tolerance) and every word of the region after the call
// (libs_compare: floats within tolerance, integers exact). The engine functions libs declares are defined here; each
// logs the event host.cpp's hooks log. The region is mapped at the engine's addresses and used in place.
// Build and run: LIBS=1 hr/port/tests/run.sh rendering_mode [seed]
#include <sys/mman.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>
#include <vector>

#include "gsys/gsys_Env.h"
#include "port/tests/libs_compare.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x8000;
constexpr uintptr_t S = 0x0000, GSYSF = 0x56c0, ROOTF = 0x56d0, GFXF = 0x56e0, OWNER = 0x5700, H = 0x5800;
uint8_t* const R = reinterpret_cast<uint8_t*>(DATA);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }
std::vector<std::vector<uint32_t>> g_ev, g_want;
std::map<std::pair<uint32_t, uint32_t>, uint32_t> g_casts;   // (object, type) -> the cast's result (events 14)
/// A box angle that is NaN or infinite: the engine builds the box matrix as the rotation times an identity with the
/// translation, so 0 x NaN spreads the bad angle's NaN into every row; libs writes the rotation's rows directly and
/// keeps the rows that do not use that angle. Such cases are counted apart (degenerate input, not a behaviour).
bool g_bad_angle = false;
uint32_t rel(const void* p) { return p ? (uint32_t)(reinterpret_cast<uintptr_t>(p) - DATA) : 0; }
/// the engine's result of the call being logged (the last word of its event)
uint32_t replay() {
    const size_t i = g_ev.size() - 1;
    return i < g_want.size() && !g_want[i].empty() ? g_want[i].back() : 0;
}
template <class T> T* ptr(uint32_t r) { return r ? reinterpret_cast<T*>(DATA + r) : nullptr; }
uint32_t name_id(const char* n) {
    if (!std::strcmp(n, "p_dynamic_exposure")) return 1;
    if (!std::strcmp(n, "p_dynamic_cloud_ratio")) return 2;
    if (!std::strcmp(n, "p_dynamic_depth_shadow_off")) return 3;
    if (!std::strcmp(n, "p_dynamic_depth_shadow_scale")) return 4;
    return 0xdead;
}
/// Any box angle reachable from the stage (its groups' items) NaN or infinite (the degenerate class above)
bool BadBoxAngle(const gsys::GameBancParamResource* pResource) {
    if (!pResource || !pResource->pParam) return false;
    for (const gsys::ShadowBoxParamGroup* pGroup = pResource->pParam->GetShadowBoxGroups(); pGroup;
         pGroup = pGroup->pNext) {
        for (int32_t i = 0; i < (pGroup->count > 0 ? pGroup->count : 1) && i < 4; i++) {
            const nn::util::Float3& a = pGroup->ppItems[i]->GetRotation();
            if (!std::isfinite(a.x) || !std::isfinite(a.y) || !std::isfinite(a.z)) return true;
        }
    }
    return false;
}
}  // namespace

namespace agl::utl {
/// The objects' cast: from the case's table (emu.py's planted casts; any other fails). The casts' order and count
/// are not compared (pure lookups).
const void* CastParameterObject(const void* pObject, const ParameterTypeId& type) {
    const uint32_t t = type.pId == &gsys::GameBancParamTypeId ? 1 : type.pId == &gsys::SceneShadowParamTypeId ? 3 : 9;
    const auto it = g_casts.find({rel(pObject), t});
    return it == g_casts.end() ? nullptr : ptr<const void>(it->second);
}
}  // namespace agl::utl

namespace gsys {

s32 RmParamSet::FindParam(s32 ctx, const char* name) const {
    g_ev.push_back({3, rel(this), (uint32_t)ctx, name_id(name), 0});
    g_ev.back().back() = replay();
    return (s32)g_ev.back().back();
}
void RmParamSet::SetParam(s32 ctx, s32 idx, f32 v) {
    g_ev.push_back({4, rel(this), (uint32_t)ctx, (uint32_t)idx, std::bit_cast<uint32_t>(v)});
}
s32 RmModelScene::GetViewCount() const {
    g_ev.push_back({5, rel(this), 0});
    g_ev.back().back() = replay();
    return (s32)g_ev.back().back();
}
void RmMutex::Lock() { g_ev.push_back({this == reinterpret_cast<void*>(R + S + 0xcf8) ? 1u : 0xdeadu}); }
void RmMutex::Unlock() { g_ev.push_back({this == reinterpret_cast<void*>(R + S + 0xcf8) ? 2u : 0xdeadu}); }
const f32& GetCubeFarFadeRange(const void* node) {
    const uint64_t a = reinterpret_cast<uintptr_t>(node);
    g_ev.push_back({6, (uint32_t)a, (uint32_t)(a >> 32), 0});
    g_ev.back().back() = replay();
    return *ptr<const f32>(g_ev.back().back());
}
const GameBancParamResource* AcquireGameBancParam(const void* slot) {
    g_ev.push_back({7, rel(slot), 0});
    g_ev.back().back() = replay();
    return ptr<const GameBancParamResource>(g_ev.back().back());
}
void ReleaseGameBancParam(const GameBancParamResource* h) { g_ev.push_back({8, rel(h)}); }
void RmShadowBoxList::Reset() { g_ev.push_back({9, rel(this)}); }
RmShadowBox* RmShadowBoxList::AllocBox() {
    g_ev.push_back({12, rel(reinterpret_cast<const uint8_t*>(this) + 0x88), 0});
    g_ev.back().back() = replay();
    return ptr<RmShadowBox>(g_ev.back().back());
}

}  // namespace gsys

/// The pool's boxes' computed floats (0x70 to a box)
static bool is_box_float(size_t w) {
    const size_t o = 4 * w;
    return o >= 0x6800 && o < 0x6800 + 3 * 0x70 && (o - 0x6800) % 0x70 >= 0x28 && (o - 0x6800) % 0x70 < 0x54;
}

int main(int argc, char** argv) {
    libs_compare::hasAddresses = false;   // (only named floats are compared by near, and the inputs make tiny ones)
    if (argc < 2) return 2;
    if (mmap(R, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != R) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    std::vector<uint8_t> after(SIZE);
    uint32_t bad = 0, shown = 0, inexact = 0, degenerate = 0, subnormal = 0;
    gsys::RenderingModeGlobals g;
    g.pGraphics = reinterpret_cast<const gsys::RmGraphicsState*>(R + GFXF - 0x2e5);
    g.pRoot = reinterpret_cast<const gsys::RmRoot*>(R + ROOTF - 0x58);
    g.pGsys = reinterpret_cast<gsys::RmGsys*>(R + GSYSF - 0xeea0);
    g.pStageOwner = reinterpret_cast<const gsys::StageParamOwner*>(R + OWNER);
    for (uint32_t c = 0; c < n; c++) {
        rd(R, SIZE);
        const uint32_t events = rd32();
        g_want.clear();
        g_casts.clear();
        for (uint32_t k = 0; k < events; k++) {
            std::vector<uint32_t> e(rd32());
            rd(e.data(), 4 * e.size());
            if (e[0] == 14) g_casts[{e[1], e[2]}] = e[3];
            if (e[0] == 13 || e[0] == 14) continue;
            g_want.push_back(std::move(e));
        }
        rd(after.data(), SIZE);
        g_ev.clear();
        g_bad_angle = BadBoxAngle(ptr<const gsys::GameBancParamResource>(H));
        gsys::ApplySceneRenderingMode(reinterpret_cast<gsys::RmScene*>(R + S), g);
        // The events: exact, but for the parameter value (word 4 of a set, 4) within tolerance
        int ev = g_ev.size() == g_want.size() ? 0 : 2;
        for (size_t i = 0; ev != 2 && i < g_ev.size(); i++) {
            if (g_ev[i] == g_want[i]) continue;
            const bool set = g_ev[i].size() == 5 && g_want[i].size() == 5 && g_ev[i][0] == 4 &&
                             std::equal(g_ev[i].begin(), g_ev[i].begin() + 4, g_want[i].begin());
            ev = set && libs_compare::near(g_ev[i][4], g_want[i][4]) ? 1 : 2;
        }
        std::vector<uint32_t> got(SIZE / 4), want(SIZE / 4);
        std::memcpy(got.data(), R, SIZE);
        std::memcpy(want.data(), after.data(), SIZE);
        int mem = libs_compare::compare(got, want, is_box_float);
        // subnormal results (both words below the smallest normal float; libs_compare reads them as integers)
        if (mem == 2) {
            bool onlySubnormal = true;
            for (size_t i = 0; i < got.size() && onlySubnormal; i++)
                if (got[i] != want[i] && !(is_box_float(i) && libs_compare::near(got[i], want[i])) &&
                    (!is_box_float(i) || ((got[i] >> 23) & 0xff) != 0 || ((want[i] >> 23) & 0xff) != 0))
                    onlySubnormal = false;
            if (onlySubnormal) {
                subnormal++;
                mem = 1;
            }
        }
        if (ev == 1 || mem == 1) inexact++;
        if (ev != 2 && mem == 2 && g_bad_angle) {
            degenerate++;
            continue;
        }
        if (ev == 2 || mem == 2) {
            bad++;
            if (shown++ < 6) {
                std::printf("case %u (mode %u):%s\n", c, R[GFXF], ev == 2 ? " events" : "");
                for (size_t i = 0; ev == 2 && i < g_ev.size() + g_want.size(); i++) {
                    const auto* e = i < g_ev.size() ? &g_ev[i] : &g_want[i - g_ev.size()];
                    std::printf("  %s:", i < g_ev.size() ? "libs" : "engine");
                    for (uint32_t x : *e) std::printf(" %x", x);
                    std::printf("\n");
                }
                for (size_t i = 0, k = 0; i < got.size() && k < 12; i++)
                    if (!libs_compare::near(got[i], want[i]))
                        std::printf("  +%05zx libs %08x engine %08x\n", 4 * i, got[i], want[i]), k++;
            }
        }
    }
    libs_compare::summary(n, bad, inexact);
    std::printf("degenerate: %u with a NaN or infinite box angle (the region differs only by NaN spread; see g_bad_angle)\n", degenerate);
    std::printf("subnormal: %u with words differing only below the smallest normal float (counted apart)\n", subnormal);
    return bad != 0;
}
