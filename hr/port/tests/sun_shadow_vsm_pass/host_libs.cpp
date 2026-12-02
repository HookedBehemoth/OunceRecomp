// The libs/ variant of host.cpp: gsys::SunShadowTarget::DrawVarianceShadowMap (libs/src/gsys/gsys_SunShadowTarget.cpp)
// on the cases emu.py wrote, its declared draw functions logged as the engine's calls (BeginShadowColorTarget: the
// view's apply, which clears its dirty word, then the framebuffer and viewport words; DrawFullscreenQuad: DrawElements
// when the quad's count is nonzero; SetupShaderProgram: the word cleared), against the engine's call log, bitwise;
// then the target's written words (pSampledView, flags750, pVsmTarget).
// Set apart (not counted): cases that agree once every NaN in a uniform's values is taken as one NaN (a zero width
// and height: 0 / 0, whose NaN's sign is the host's).
// Build and run: LIBS=1 hr/port/tests/run.sh sun_shadow_vsm_pass [seed]
#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "port/tests/libs_compare.h"

namespace {

constexpr uint32_t ev(char c, int n = 0) { return (uint32_t)c | (uint32_t)n << 8; }
using Entry = std::vector<uint64_t>;
std::vector<Entry> g_log;
void record(Entry e) { g_log.push_back(std::move(e)); }
uint64_t f2u(float f) { return std::bit_cast<uint32_t>(f); }
uint64_t s64(int32_t v) { return (uint64_t)(int64_t)v; }

gsys::SunShadowTarget g_target;
gsys::ShadowDepthArray g_depth;
int g_vsm_obj, g_temp_obj;
gsys::ShadowShaderProgram g_prog[7];
gsys::ShadowShaderUniform g_slots[7][4];
gsys::ShadowShaderVariations g_variations;
int32_t g_needed;
uint32_t g_quad, g_rotation;
void* g_temp;

uint64_t tag(const void* p) {
    if (p == &g_depth) return 1;
    if (p == &g_vsm_obj) return 2;
    if (p == &g_temp_obj) return 3;
    return 0;
}
uint64_t pid(const gsys::ShadowShaderProgram& p) { return (uint64_t)(&p - g_prog); }

void desc(Entry& e, const gsys::ShadowTextureDesc& d) {
    const char* n = d.pName;
    e.push_back(std::strcmp(n, "vsm") == 0 ? 1 : std::strcmp(n, "vsm_temp") == 0 ? 2 : 0);
    for (uint64_t v : {(uint64_t)d.format, (uint64_t)d.textureType, s64(d.width), s64(d.height), s64(d.layerCount),
                       (uint64_t)d.mipCount, d.word20, (uint64_t)d.word28, (uint64_t)d.word2C, (uint64_t)d.flags})
        e.push_back(v);
}
void vpfb(Entry& e, const gsys::ShadowViewport& vp, const gsys::ShadowFramebufferSize& fb, bool fb_first) {
    Entry a{f2u(vp.minX), f2u(vp.minY), f2u(vp.maxX), f2u(vp.maxY), (uint32_t)vp.rotation, f2u(vp.minZ), f2u(vp.maxZ)};
    Entry b{f2u(fb.width), f2u(fb.height), f2u(fb.minX), f2u(fb.minY), f2u(fb.maxX), f2u(fb.maxY)};
    for (uint64_t v : fb_first ? b : a) e.push_back(v);
    for (uint64_t v : fb_first ? a : b) e.push_back(v);
}

/// The log with every NaN among the uniforms' values made one NaN
std::vector<Entry> nan_canonical(std::vector<Entry> l) {
    for (Entry& e : l)
        if (!e.empty() && e[0] == ev('U'))
            for (size_t i = 4; i < e.size(); i++)
                if ((e[i] & 0x7f800000) == 0x7f800000 && (e[i] & 0x7fffff) != 0) e[i] = 0x7fc00000;
    return l;
}

template <class T> T rd(FILE* f) { T v{}; if (std::fread(&v, sizeof v, 1, f) != 1) { std::puts("short read"); std::exit(2); } return v; }

}  // namespace

namespace gsys {
s32 GetDeviceRotation() { return (s32)g_rotation; }
ShadowShaderVariations& GetVsmShaderVariations() { return g_variations; }
s32 GetShadowTextureLayerCount(const ShadowDepthArray& d) { if (&d != &g_depth) std::abort(); record({ev('L')}); return g_needed; }
void AllocateShadowTexture(void** pp, ShadowPassHolder*, u8 keep, const ShadowTextureDesc& d) {
    if (pp != &g_target.pVsmTarget) std::abort();
    Entry e{ev('E'), keep};
    desc(e, d);
    record(e);
    *pp = &g_vsm_obj;
}
void CreateShadowTextureView(void* pView, void* pTexture) {
    if (pView != g_target.vsmView) std::abort();
    record({ev('V'), tag(pTexture)});
}
void* AllocateShadowTemporary(ShadowPassHolder*, const ShadowTextureDesc& d, u32 mode) {
    Entry e{ev('A'), mode};
    desc(e, d);
    record(e);
    return g_temp;
}
void FreeShadowTemporary(void* p) { record({ev('Q'), tag(p)}); }
void SetVsmDrawState(ShadowPassHolder*) { record({ev('S')}); }
void SetShadowViewportScissor(const ShadowViewport& vp, ShadowPassHolder*, const ShadowFramebufferSize& fb) {
    Entry e{ev('P')};
    vpfb(e, vp, fb, false);
    record(e);
}
void BindFullscreenQuad(ShadowPassHolder*) { record({ev('G', 1)}); record({ev('G', 2)}); }
void BindShaderProgram(ShadowShaderProgram& p, ShadowPassHolder*) { record({ev('B'), pid(p)}); }
void SetupShaderProgram(ShadowShaderProgram& p) { record({ev('Y'), pid(p)}); p.setupPending = 0; }
void SetShaderUniform(const ShadowShaderUniform& u, ShadowPassHolder*, u32 count, const f32* v) {
    const size_t i = (size_t)(&u - &g_slots[0][0]);
    Entry e{ev('U'), i / 4, i % 4, count};
    for (uint32_t k = 0; k < count; k++) e.push_back(f2u(v[k]));
    record(e);
}
void CommitShaderProgram(ShadowShaderProgram& p, ShadowPassHolder*) { record({ev('C'), pid(p)}); }
void BindShaderTexture(ShadowShaderProgram& p, ShadowPassHolder*, u32 sampler, const ShadowSamplerTexture& t) {
    if (sampler != 0) std::abort();
    record({ev('T'), pid(p), tag(t.pTexture), t.viewBytes[0], t.viewBytes[1], t.viewBytes[2]});
}
void BeginShadowColorTarget(ShadowColorTargetView& v, ShadowPassHolder*, const ShadowFramebufferSize& fb,
                            const ShadowViewport& vp) {
    record({ev('R'), tag(v.pTexture), v.dirty, v.layer, v.slice});
    v.dirty = 0;
    Entry e{ev('F')};
    vpfb(e, vp, fb, true);
    record(e);
}
void DrawFullscreenQuad(ShadowPassHolder*) { if (g_quad) record({ev('D'), 5, 2, g_quad, 0x1234567890}); }
void EndShadowColorTarget(const ShadowFramebufferSize&, ShadowPassHolder*) { record({ev('X')}); }
void ShadowTextureBarrier(const void* t, ShadowPassHolder*, u64 bits) { record({ev('Z'), tag(t), bits}); }
void SunShadowTarget::FinishVarianceShadowMap() { record({ev('W')}); }

// The rest of the target's declared functions (not called here)
void SetShadowViewport(const ShadowViewport&, ShadowPassHolder*, void*) {}
void SetShadowScissor(const ShadowViewport&, ShadowPassHolder*, void*) {}
void SetupShadowRenderTarget(void*, ShadowPassHolder*, const ShadowViewport&, u32, u32, const f32[33]) {}
void FreeShadowBlock(void*) {}
s32 SunShadowTarget::GetNeededLayerCount() { return 0; }
void SunShadowTarget::Release() {}
void AllocateSunShadowTarget(SunShadowTarget*, const void*, s32, u32) {}
}  // namespace gsys

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    FILE* f = std::fopen(argv[1], "rb");
    if (!f) return 2;
    const uint32_t n = rd<uint32_t>(f);
    uint32_t bad = 0, apart = 0;
    for (uint32_t c = 0; c < n; c++) {
        const uint32_t count = rd<uint32_t>(f);
        g_needed = rd<int32_t>(f);
        g_depth.layerCount = rd<uint16_t>(f);
        g_depth.textureType = rd<uint16_t>(f);
        gsys::SunShadowTarget& t = g_target;
        t = {};
        t.mapWidth = rd<int32_t>(f);
        t.mapHeight = rd<int32_t>(f);
        t.viewOverride = rd<uint8_t>(f);
        t.flags750 = rd<uint8_t>(f);
        g_rotation = rd<uint32_t>(f);
        g_temp = rd<uint64_t>(f) ? &g_temp_obj : nullptr;
        g_quad = rd<uint32_t>(f);
        for (int p = 0; p < 7; p++) {
            g_prog[p] = {};
            g_prog[p].setupPending = rd<uint32_t>(f);
            g_prog[p].uniformCount = rd<uint32_t>(f);
            for (int s = 0; s < 4; s++) g_slots[p][s].location = rd<int32_t>(f);
            g_prog[p].pUniforms = g_slots[p];
        }
        g_variations.pBase = &g_prog[0];
        g_variations.count = count;
        g_variations.pOthers = &g_prog[1];
        t.pDepthArray = &g_depth;
        const uint64_t e_view = rd<uint64_t>(f);
        const uint8_t e_750 = rd<uint8_t>(f);
        const uint64_t e_vsm = rd<uint64_t>(f);
        std::vector<Entry> elog(rd<uint32_t>(f));
        for (Entry& e : elog) {
            e.resize(rd<uint32_t>(f));
            for (uint64_t& v : e) v = rd<uint64_t>(f);
        }
        g_log.clear();
        t.DrawVarianceShadowMap(nullptr);
        const bool words = e_view == 0x2e8 && t.pSampledView == t.vsmView && e_750 == t.flags750 &&
                           e_vsm == 0x101600 && t.pVsmTarget == &g_vsm_obj;
        if (words && g_log == elog) continue;
        if (words && nan_canonical(g_log) == nan_canonical(elog)) { apart++; continue; }
        if (bad++ < 5) {
            std::printf("case %u differs (log %zu / %zu, 750 %02x / %02x)\n", c, g_log.size(), elog.size(), e_750,
                        t.flags750);
            for (size_t i = 0; i < std::max(g_log.size(), elog.size()); i++) {
                if (i < g_log.size() && i < elog.size() && g_log[i] == elog[i]) continue;
                std::printf("  %zu:", i);
                if (i < elog.size()) for (uint64_t v : elog[i]) std::printf(" %llx", (unsigned long long)v);
                std::printf("  |");
                if (i < g_log.size()) for (uint64_t v : g_log[i]) std::printf(" %llx", (unsigned long long)v);
                std::printf("\n");
                break;
            }
        }
    }
    libs_compare::summary(n, bad, 0);
    std::printf("set apart: %u\n", apart);
    return bad != 0;
}
