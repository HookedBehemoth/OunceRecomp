// Verified against 0x8035d270..0x8035d3d0 by line on 2026-11-27 (operand order, load / store widths, the hooks'
// arguments): 0 deviations fixed. Differential test hr/port/tests/view_focus_smooth/ (the image's math_powf run in the
// emulator): 88 / 88, seeds 1..3, 0 differ, 14 / 14 mutations. math_powf is called as hr/port/math/powf.cpp (no hook).
// view_focus_smooth 0x8035d270 (88 instructions, 0x8035d270..0x8035d3d0, whole), from scene_resolution_update
// 0x831f3200 (bl at +0x6a4: x0 = [scene+0xb78], w1 the view index, x2 the focus owner, s0 = [[g_84c9e890]+0x10],
// the frame step).
//
// The shadow focus: the per-view record's smoothed distance +0xc eases toward the target +8 by 1 − (1 − D+0x18)^step;
// with mode D+0x20 == 1 the focus +0 is the smoothed one, 0 the direct one (+4), else +0 is kept. Then the two points
// along the owner's view axis: eye − focus · z (+0x10) and eye − direct · z (+0x1c), from the inverse of the owner's
// 3x4 (the matrix object [O+0x78] + 8, or [O+0x1f0] + 0x10 with O+0x8a & 0x21 and bit 1 (unless D+0x21 bit 1),
// or &g_84ea1c80 + 8 when [O+0x78] is null on that path). Nothing without the owner or its [O+0x78].
// sun_shadow_split_update (shadow/sun_shadow_split_update.h) reads +0 as the focus, through the env update's copy
// into the sun's per-view record (env::SunViewRecord::unk_00).
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::shadow {

/// A per-view focus record ([D+0x10] + 0x28·view)
struct FocusView {
    float focus = 0;                      // +0x00: the focus distance (mode 0: direct, 1: smoothed, else kept)
    float direct = 0;                     // +0x04: the unsmoothed focus
    float target = 0;                     // +0x08: the smoothed value's target
    float smoothed = 0;                   // +0x0c: eases toward target
    float focus_point[3] = {};            // +0x10: eye − focus · z
    float direct_point[3] = {};           // +0x1c: eye − direct · z
};
static_assert(sizeof(FocusView) == 0x28 && offsetof(FocusView, focus_point) == 0x10 &&
              offsetof(FocusView, direct_point) == 0x1c);

/// The focus set D ([scene+0xb78])
struct FocusSet {
    uint8_t unk_0[8] = {};
    uint32_t view_count = 0;              // +0x08: an index at or past it takes view 0
    uint8_t unk_c[4] = {};
    FocusView* views = nullptr;           // +0x10
    float smoothing = 0;                  // +0x18: the per-step rate (1 − it is powf's base)
    uint8_t unk_1c[4] = {};
    uint8_t mode = 0;                     // +0x20
    uint8_t flags = 0;                    // +0x21: bit 1: always [O+0x78]
};
static_assert(offsetof(FocusSet, view_count) == 0x8 && offsetof(FocusSet, views) == 0x10 &&
              offsetof(FocusSet, smoothing) == 0x18 && offsetof(FocusSet, mode) == 0x20 && offsetof(FocusSet, flags) == 0x21);

/// A matrix object: a 3x4 at +8 (the owner's [O+0x78]; [O+0x1f0] is read from its +8 as the same shape)
struct FocusMatrixObject {
    uint8_t unk_0[8] = {};
    float matrix[3][4] = {};              // +0x08
};
static_assert(offsetof(FocusMatrixObject, matrix) == 0x8);

/// The focus owner O (x2; the same fields as the local shadow's caster record: env::Frame::ShadowRecordLinks)
struct FocusOwner {
    uint8_t unk_0[0x78] = {};
    const FocusMatrixObject* transform = nullptr;   // +0x78
    const void* projection = nullptr;     // +0x80: the projection object (sun_shadow_view_update)
    uint8_t unk_88[2] = {};
    uint16_t flags = 0;                   // +0x8a: & 0x21 and bit 1: the attachment's matrix
    uint8_t unk_8c[0x1f0 - 0x8c] = {};
    const uint8_t* attachment = nullptr;  // +0x1f0: its 3x4 at +0x10 (its projection object at [+0x160]: the view
                                          // update)
    // Read by sun_shadow_view_update only (view_focus_smooth's callers may pass a shorter object):
    uint8_t unk_1f8[0x8e9 - 0x1f8] = {};
    uint8_t unk_8e9 = 0;                  // +0x8e9: bit 3: the view update's override does not allocate
};
static_assert(offsetof(FocusOwner, transform) == 0x78 && offsetof(FocusOwner, projection) == 0x80 &&
              offsetof(FocusOwner, flags) == 0x8a && offsetof(FocusOwner, attachment) == 0x1f0 &&
              offsetof(FocusOwner, unk_8e9) == 0x8e9);

// ---- hooks ----------------------------------------------------------------------------------------------------

/// mtx34_inverse 0x8035d5a0 (sp, matrix): the 3x4 inverse into `out` (the return value is not read; a singular
/// matrix leaves `out` as it was: the stack's residue, U; the port's out starts at zero)
void focus_mtx34_inverse(float out[3][4], const float in[3][4]);

// ---- the port -------------------------------------------------------------------------------------------------

/// view_focus_smooth 0x8035d270 (D, view index, O or null, step); `default_object` is &g_84ea1c80 (its 3x4 at +8)
void view_focus_smooth(FocusSet& d, uint32_t view_index, const FocusOwner* owner, float step,
                       const FocusMatrixObject* default_object);

}  // namespace hr::port::shadow
