// Verified against 0x8027b740..0x8027baa4 by line on 2026-11-27: 0 deviations fixed
// Tested by unicorn differential (vfx_pass_water test: hr/port/tests/vfx_pass_water/).
// Sections (see view_kind_method.h for the unit):
//   vfx_draw_view_kind_method 0x8027b740..0x8027baa4
#include "port/vfx/view_kind_method.h"

#include <cmath>
#include <cstring>

#include "port/a64.h"
#include "port/math/a64_arith.h"
#include "port/math/a64_fused.h"
#include "port/vfx/draw_method.h"

namespace hr::port::vfx {
namespace {

/// g_83e79fe0: the manager offset of each kind's variation selector (kinds 1..4; read as 64-bit offsets)
constexpr uint64_t kKindSelectorOffset[4] = {0x1404, 0x1404, 0x1404, 0x1408};

/// The gate of B3..B7 and B13..B25: some group word of the view's set (count read as a signed word, cmp #1 / b.lt),
/// else the system's last group, has an emitter set with the mask. The system is re-read from mgr per call.
bool view_has_emitters(const VfxManager& mgr, const VfxGroupSet& g, uint32_t mask) {
    const int32_t count = g.count;
    for (int32_t i = 0; i < count; ++i)
        if (vfx_group_has_emitters(mgr.system, g.groups[i], mask)) return true;
    VfxSystem* sys = mgr.system;
    return vfx_group_has_emitters(sys, vfx_last_group(sys), mask);
}

}  // namespace

// ---- vfx_draw_view_kind_method (0x8027b740..0x8027baa4) ----

void vfx_draw_view_kind_method(const VfxDrawView& view, VfxGfxContext* gfx, uint32_t method, int32_t kind,
                               const uint8_t* view_rows, const uint8_t* projection, const uint8_t* camera,
                               int32_t value_a8, VfxManager* mgr, const VfxPrimitiveTextures& prims,
                               VfxHooks& hooks) {
    if ((3 & ~(uint32_t)view.flags) != 0) return;                          // 0x8027b780 bics: bits 0 and 1
    if (!mgr) return;                                                      // 0x8027b794
    const uint32_t mask = 1u << (method & 31);                             // lsl w22
    if (!(mgr->method_enable & mask)) return;                              // 0x8027b7a8
    if (!view_has_emitters(*mgr, *view.groups, mask)) return;              // B3..B7

    // B8..B12: the core's slots from the primitive textures (both words ldrsw)
    const uint32_t view_index = view.index;                                // 0x8027b810 ldrb [view+8]
    VfxSystem* sys = mgr->system;                                          // [[x28]+0x1030]
    const VfxAglTexture* depth = prims.depth32_1;                          // x26 = [G+0xd0]
    const int32_t white_slot = prims.white_2d->slot;                       // 0x8027b838
    vfx_core_slot_set(sys, hooks.core_number(), white_slot);
    const int32_t depth_slot = depth->slot;                                // 0x8027b860
    vfx_core_texture_set(sys, hooks.core_number(), depth_slot);

    // B12..B25: the method and the groups again (mgr re-read at 0x8027b87c)
    if (!(mgr->method_enable & mask)) return;
    const VfxGroupSet* groups = view.groups;                               // 0x8027b88c
    const int32_t group_count = groups->count;                             // w19
    if (!view_has_emitters(*mgr, *groups, mask)) return;

    // B16..B20: the camera block (sp+0x30)
    VfxCameraBlock cb;
    std::memset(&cb, 0, sizeof cb);                                        // +0xac is not written
    cb.width = 0;                                                          // str wzr [sp,#0xac]
    cb.value_98 = 0;                                                       // str xzr [sp,#0xc8]
    cb.value_9c = 0;
    cb.method = 0x20;                                                      // 0x8027b8d8
    cb.gfx = nullptr;                                                      // str xzr [sp,#0xe0]
    cb.variation = 0;                                                      // stp xzr, xzr [sp,#0xf0]
    cb.unk_c4 = 0;
    cb.texture = 0;
    cb.pass_ctx = nullptr;                                                 // stp xzr, xzr [sp,#0x118]
    cb.unk_f0 = 0;
    cb.near_84 = f32_from_bits(0x3dcccccd);                                // stur [x8,#0x84]
    cb.far_88 = 1.0f;
    cb.value_8c = 1.0f;                                                    // stur [x8,#0x8c]
    cb.value_90 = 1.0f;
    cb.value_94 = 1.0f;                                                    // [sp,#0xc4]
    cb.view_index = view_index;                                            // [sp,#0xe8]
    cb.target_d0 = -1;                                                     // stp x9 = -1, xzr [sp,#0x100]
    cb.target_d4 = -1;
    cb.unk_d8 = 0;
    cb.groups = view.groups;                                               // 0x8027b910 re-read
    if ((uint32_t)(kind - 1) <= 3) {                                       // sub w9, cmp #3, b.hi
        const uint64_t off = kKindSelectorOffset[(uint32_t)(kind - 1)];
        cb.unk_c4 = (uint32_t)kind;                                        // CB+0xc4: the kind
        cb.method = method;
        cb.variation = load<uint32_t>(mgr, off);                           // ldr w9, [x28, x9]
    }

    std::memcpy(cb.view, view_rows, 0x30);
    std::memcpy(cb.projection, projection, 0x40);
    cb.camera_extra = camera;                                              // str x21 [sp,#0xd0]
    cb.unk_a8 = value_a8;                                                  // [sp,#0xd8]
    const float(&m)[3][4] = cb.view;
    const float n13 = a64::fneg(m[1][3]);                                  // fneg s4
    // 0x8027b974..0x8027b9a0: fneg, fmul, then fmls twice per axis (scene_method's 0x8027c58c..0x8027c5c4 shape;
    // fmls d, n, m = FPMulAdd(d, -n, m): a64 fmsub(n, m, d), NaN results A64's)
    cb.eye[0] = a64::fmsub(m[2][0], m[2][3], a64::fmsub(m[0][0], m[0][3], a64::fmul(n13, m[1][0])));
    cb.eye[1] = a64::fmsub(m[2][3], m[2][1], a64::fmsub(m[0][3], m[0][1], a64::fmul(n13, m[1][1])));
    cb.eye[2] = a64::fmsub(m[2][3], m[2][2], a64::fmsub(m[0][3], m[0][2], a64::fmul(n13, m[1][2])));

    // 0x8027b9ac..0x8027b9e4: the size of Depth32_1 ([[G]+0xd0] re-read), ucvtf
    const VfxAglTexture* size_tex = prims.depth32_1;
    const uint32_t w = size_tex->width;
    const uint32_t h = size_tex->height;
    cb.width = (float)(w > 1 ? w : 1u);                                    // csinc hi
    cb.height = (float)(size_tex->unk_4a == 3 ? h : (h > 1 ? h : 1u));     // csel eq
    if (camera) {                                                          // B19
        cb.near_84 = load<float>(camera, 0x1c8);                           // ldr x9 [x21,#0x1c8] (8 bytes)
        cb.far_88 = load<float>(camera, 0x1cc);
        cb.value_8c = load<float>(camera, 0x1d4);
        cb.value_90 = load<float>(camera, 0x1d0);
        cb.value_94 = load<float>(camera, 0x1dc);
        cb.value_98 = load<float>(camera, 0x1e8);
        cb.value_9c = load<float>(camera, 0x1ec);
    }
    cb.gfx = gfx;                                                          // 0x8027ba34
    draw_method_dispatch(*mgr, gfx, groups->groups, group_count, mask, cb, (view.flags >> 2) & 1, hooks);
}

}  // namespace hr::port::vfx
