// UNVERIFIED. vfx_gsys_renderer_pass_switch 0x8003bf90; see the header.
#include "port/vfx/gsys_pass_switch.h"

#include <bit>
#include <cstring>

#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"
#include "port/vfx/renderer_module.h"

namespace hr::port::vfx {

void vfx_gsys_renderer_pass_switch(const VfxRenderer* r, VfxRenderInfo& ri, const VfxGsysGlobals& g, VfxGsysHooks& hooks) {
    using namespace a64;
    if (vfx_renderer_draw_pass(r) != 7) return;                           // B0..B2 (slot +0x3b0)
    if (vfx_renderer_flag(r, 3)) return;                                  // B4 (slot +0x2e0)
    const uint8_t* gs = g.gsys;                                           // B5
    uint32_t i;
    std::memcpy(&i, gs + 0x30c, 4);
    i = 1u - i;
    const uint8_t* rec = gs + 0xf2d0 + (i < 2 ? (uint64_t)i * 12 : 0);
    if (rec[0] != 1) return;
    // B6: t = f_8003c3e0 (em)
    const VfxEmitterTranslation* em = reinterpret_cast<const VfxEmitterTranslation*>(ri.emitter);
    float t[3];
    for (int k = 0; k < 3; k++) t[k] = fmadd(em->scale[k], em->dir[k], em->base[k]);
    // The position: lane 3 of the eset matrix times (rotation | t)
    const VfxEmitterSet* es = ri.eset;
    float pos[3];
    for (int k = 0; k < 3; k++) {
        float v = fmadd(t[0], es->world[0][k], es->world[3][k]);         // fmla v7, v4, v2.s[k]
        v = fmadd(t[1], es->world[1][k], v);
        pos[k] = fmadd(t[2], es->world[2][k], v);
    }
    auto f = [gs](size_t off) { float v; std::memcpy(&v, gs + off, 4); return v; };
    const float ex = f(0x3f0), ey = f(0x3f4), ez = f(0x3f8);
    float dx = fsub(f(0x3fc), ex);
    float dz = fsub(f(0x404), ez);
    float dy = fsub(f(0x400), ey);
    float len = fsqrt(fmadd(dz, dz, fmadd(dy, dy, fmul(dx, dx))));
    if (len <= std::bit_cast<float>(0x29cccccdu)) {                       // b.ls (unordered goes on)
        dx = 0, dy = 0, dz = 0;                                           // B12
    } else {
        if (len == std::bit_cast<float>(0x7f800000u)) {                   // B13
            const float k = std::bit_cast<float>(0x1f13cd3bu);           // g_83e60ccc
            dx = fmul(dx, k), dy = fmul(dy, k), dz = fmul(dz, k);
            len = fsqrt(fmadd(dz, dz, fmadd(dy, dy, fmul(dx, dx))));
        }
        const float inv = fdiv(1.0f, len);                                // B8
        dx = fmul(inv, dx), dy = fmul(inv, dy), dz = fmul(inv, dz);
    }
    // B9
    const float pz = fsub(pos[2], ez), py = fsub(pos[1], ey);
    const float a = fmul(dz, pz);
    const float px = fsub(pos[0], ex);
    const float dist = fmadd(dx, px, fmadd(dy, py, a));
    const float* p = hooks.renderer_param(r, "NSurface/AfterDofAutoSwitchDist", 0x1f);   // blr [[r]+0x18]
    const float val = p ? *p : 3.0f;                                      // B10 / B15
    float near;
    std::memcpy(&near, rec + 8, 4);
    const float lim = fadd(near, val);                                    // B11
    ri.renderer_pass = (dist < lim || is_nan(dist) || is_nan(lim)) ? 7 : 6;   // csel lt
}

}  // namespace hr::port::vfx
