// The libs/ variant of host.cpp: gsys::SunShadowTarget::BeginCascade (libs/src/gsys/gsys_SunShadowTarget.cpp) for
// the view size and bounds (+0x6f0..+0x707, the slice handed in through layersPerSlice = 1 and the cascade; the draw
// functions stubs) and gsys::CalcCascadeScissor for the scissor rectangle, against emu.py's engine spans, within
// libs_compare's tolerance.
// Set apart (not counted): view cases whose comparison fails with a NaN result (fmaxnm and fcsel order NaN apart from
// plain comparisons), and scissor cases whose comparison fails with a special input (an infinity, NaN, a denormal or a
// value past 1e9 after scaling: the engine's fcvtzs saturates and wraps) or a floor / ceil argument within 1e-4 of an
// integer but not one, in double (the order of rounding of the product decides it).
// Build and run: LIBS=1 hr/port/tests/run.sh cascade_target [seed]
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gsys/gsys_SunShadow.h"
#include "port/tests/libs_compare.h"

namespace gsys {
s32 GetDeviceRotation() { return 0; }
void SetShadowViewport(const ShadowViewport&, agl::JobHolder*, void*) {}
void SetShadowScissor(const ShadowViewport&, agl::JobHolder*, void*) {}
void SetupShadowRenderTarget(void*, agl::JobHolder*, const ShadowViewport&, u32, u32, const f32[33]) {}
void FreeShadowBlock(void*) {}
s32 SunShadowTarget::GetNeededLayerCount() { return 0; }
void SunShadowTarget::Release() {}
void AllocateSunShadowTarget(SunShadowTarget*, const void*, s32, u32) {}
}  // namespace gsys

static float bf(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
static uint32_t fb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
static bool special(float x) { return !std::isfinite(x) || std::fabs(x) > 1e9f || (x != 0.0f && !std::isnormal(x)); }
static bool near_int(double x) {
    const double d = std::fabs(x - std::round(x));
    return d != 0.0 && d < 1e-4 * (std::fabs(x) + 1);
}

int main(int argc, char** argv) {
    FILE* f = std::fopen(argv[1], "rb");
    uint32_t n = 0;
    if (!f || std::fread(&n, 4, 1, f) != 1) return 2;
    uint32_t bad_view = 0, bad_rect = 0, inexact = 0, apart = 0;
    static gsys::SunShadowTarget t;
    for (uint32_t i = 0; i < n; i++) {
        struct { uint32_t slice; int32_t w, h; uint32_t view[6]; uint32_t s9, s8, m, rec[4]; uint32_t rect[4]; } c;
        if (std::fread(&c, sizeof c, 1, f) != 1) return 2;
        t = {};
        t.mapWidth = c.w, t.mapHeight = c.h;
        t.flags750 = gsys::ShadowTargetFlag::SliceByLayers, t.layersPerSlice = 1;
        t.BeginCascade(nullptr, int32_t(c.slice), {0.0f, 0.0f}, {0.0f, 0.0f}, 1);
        std::vector<uint32_t> view = {fb(t.viewWidth), fb(t.viewHeight), fb(t.viewMinX), fb(t.viewMinY), fb(t.viewMaxX), fb(t.viewMaxY)};
        std::vector<uint32_t> want_view(c.view, c.view + 6);
        int cv = libs_compare::compare_floats(view, want_view);
        if (cv == 2) {
            bool nan = false;
            for (uint32_t u : want_view) nan |= std::isnan(bf(u));
            if (nan) { apart++, cv = 0; }
            else if (bad_view++ < 5) std::printf("view case %u: slice %u size %d %d\n", i, c.slice, c.w, c.h);
        }
        const float w = bf(c.s9), h = bf(c.s8), m = bf(c.m);
        const nn::util::Float2 off = {bf(c.rec[0]), bf(c.rec[1])}, scale = {bf(c.rec[2]), bf(c.rec[3])};
        const gsys::ShadowViewport r = gsys::CalcCascadeScissor(w, h, m, off, scale);
        std::vector<uint32_t> rect = {fb(r.minX), fb(r.minY), fb(r.maxX), fb(r.maxY)};
        std::vector<uint32_t> want_rect(c.rect, c.rect + 4);
        int cr = libs_compare::compare_floats(rect, want_rect);
        if (cr == 2) {
            bool knife = special(w) || special(h) || special(m) || special(off.x) || special(off.y) || special(scale.x) || special(scale.y);
            const double args[4] = {double(w) * off.x - m, double(h) * off.y - m, double(w) * scale.x + 2.0 * m, double(h) * scale.y + 2.0 * m};
            for (double a : args) knife |= near_int(a) || std::fabs(a) > 1e9;
            if (knife) { apart++, cr = 0; }
            else if (bad_rect++ < 5)
                std::printf("rect case %u: libs %08x %08x %08x %08x engine %08x %08x %08x %08x\n", i, rect[0], rect[1], rect[2],
                            rect[3], c.rect[0], c.rect[1], c.rect[2], c.rect[3]);
        }
        inexact += (cv == 1 || cr == 1);
    }
    libs_compare::summary(n, bad_view + bad_rect, inexact);
    std::printf("%u view and %u rect differ; set apart: %u\n", bad_view, bad_rect, apart);
    return bad_view + bad_rect != 0;
}
