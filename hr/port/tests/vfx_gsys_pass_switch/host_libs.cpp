// The libs/ variant of host.cpp: compares gsys::SwitchVfxRendererPass (libs/src/gsys/gsys_VfxCallback.cpp) with the
// engine's vfx_gsys_renderer_pass_switch 0x8003bf90 from emu.py: ri.rendererPass after and the renderer parameter
// lookup. libs takes the parameter's value as an argument (hr's gsys callback looks it up, hr/vfx_port.cpp
// OnRendererPrepare); this host does that lookup the same way, logs it as the engine's stub does and replays the
// engine's result (null: 3.0f). The regions are mapped at the engine's addresses; the renderer, render info, eset and
// emitter are used in place.
// Knife edge: the pass is 7 when dist < near + switchDist, else 6. A case whose libs result differs and whose distance
// (recomputed in double) sits within 1e-4 (relative) of the limit is counted apart ("knife-edge"), not as a
// difference: a tolerance-level float difference legitimately flips it. Likewise a differing case whose position or
// distance is not finite (emu.py's inf / 3e38 inputs: inf - inf or inf * 0 gives NaN or inf by the operation order)
// is counted apart ("non-finite").
// Build and run: LIBS=1 hr/port/tests/run.sh vfx_gsys_pass_switch [seed]
#include <sys/mman.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gsys/gsys_VfxCallback.h"

namespace {
constexpr uintptr_t DATA = 0x10000000, SIZE = 0x4000, G = 0x11000000;
constexpr uintptr_t REND = 0x0000, RI = 0x800;
constexpr uintptr_t GA = 0x300, GAN = 0x110, GB = 0xf2d0, GBN = 0x20;
uint8_t* const D = reinterpret_cast<uint8_t*>(DATA);
uint8_t* const GP = reinterpret_cast<uint8_t*>(G);
FILE* fin;
void rd(void* p, size_t n) {
    if (std::fread(p, n, 1, fin) != 1) { std::puts("short read"); std::exit(2); }
}
uint32_t rd32() { uint32_t v; rd(&v, 4); return v; }

// The pass distance in double, as the engine computes it (for the knife-edge classification only)
double margin(const nn::vfx::RenderInfo& ri, const gsys::VfxGsysState& gs, const gsys::VfxDofSwitchRecord& rec,
              float sw) {
    const auto* em = reinterpret_cast<const gsys::VfxEmitterTranslation*>(ri.pEmitter);
    const float (*w)[4] = ri.pEmitterSet->GetWorldMatrix();
    double t[3], p[3], d[3];
    for (int k = 0; k < 3; k++) t[k] = (double)em->scale[k] * em->pDir[k] + em->pBase[k];
    for (int k = 0; k < 3; k++) p[k] = t[0] * w[0][k] + t[1] * w[1][k] + t[2] * w[2][k] + w[3][k];
    double len = 0;
    for (int k = 0; k < 3; k++) d[k] = (double)gs.cameraLook[k] - gs.cameraEye[k], len += d[k] * d[k];
    len = std::sqrt(len);
    double dist = 0;
    for (int k = 0; k < 3; k++) dist += (len > 1e-13 ? d[k] / len : 0.0) * (p[k] - gs.cameraEye[k]);
    const double lim = (double)rec.nearDistance + sw;
    if (!std::isfinite(dist) || !std::isfinite(lim)) return -1.0;
    return std::fabs(dist - lim) / std::fmax(1.0, std::fmax(std::fabs(dist), std::fabs(lim)));
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    if (mmap(D, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != D) return 2;
    if (mmap(GP, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) != GP) return 2;
    fin = std::fopen(argv[1], "rb");
    if (!fin) return 2;
    const uint32_t n = rd32();
    uint32_t bad = 0, shown = 0, edge = 0, nonfinite = 0;
    gsys::VfxGsysGlobals g;
    g.pGsys = reinterpret_cast<const gsys::VfxGsysState*>(GP);
    std::vector<std::vector<uint32_t>> ev, want;
    for (uint32_t c = 0; c < n; c++) {
        rd(D, SIZE), rd(GP + GA, GAN), rd(GP + GB, GBN);
        want.resize(rd32());
        for (auto& e : want) { e.resize(rd32()); rd(e.data(), 4 * e.size()); }
        const uint32_t wantPass = rd32();
        ev.clear();
        const auto* r = reinterpret_cast<const nn::vfx::Renderer*>(D + REND);
        auto& ri = *reinterpret_cast<nn::vfx::RenderInfo*>(D + RI);
        // hr's lookup (OnRendererPrepare): only when the switch can apply
        float sw = 3.0f;
        const uint32_t idx = 1u - g.pGsys->dofRecordIndex;
        const gsys::VfxDofSwitchRecord& rec = g.pGsys->dofRecords[idx < 2u ? idx : 0u];
        if (r->GetDrawPass() == 7 && !r->TestFlag(3) && rec.enabled == 1u) {
            const uint32_t v = !want.empty() && want[0].size() == 5 ? want[0][4] : 0;
            ev.push_back({1u, static_cast<uint32_t>(REND), 0x1fu, 1u, v});
            if (v) std::memcpy(&sw, D + v, 4);
        }
        gsys::SwitchVfxRendererPass(r, ri, g, sw);
        uint32_t got;
        std::memcpy(&got, D + RI + 0xa8, 4);
        const bool eb = ev != want, rb = got != wantPass;
        if (!eb && rb) {
            const double m = margin(ri, *g.pGsys, rec, sw);
            if (m < 0.0) { nonfinite++; continue; }
            if (m < 1e-4) { edge++; continue; }
        }
        if (eb || rb) {
            bad++;
            if (shown++ < 8) std::printf("case %u: libs %u engine %u%s\n", c, got, wantPass, eb ? " events" : "");
        }
    }
    std::printf("knife-edge: %u (the pass flips within 1e-4 of the limit), non-finite: %u\n", edge, nonfinite);
    std::printf("%u cases, %u differ\n", n, bad);
    return bad != 0;
}
