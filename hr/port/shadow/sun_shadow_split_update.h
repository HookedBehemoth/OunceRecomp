// Verified against 0x80492370..0x80492e10 by line on 2026-11-27 (operand order, load / store widths, the hooks' arguments;
// the Q+0xe8 writers): 0 deviations fixed. Differential test hr/port/tests/sun_shadow_split_update/: 680 / 680, seeds
// 1..3, 0 differ, 20 / 20 mutations. n <= 3 in the game, so split[i >= 4] (the frame's saved d12) is never read.
// sun_shadow_split_update 0x80492370 (680 instructions, 0x80492370..0x80492e10, whole), from
// scene_env_procedural_update 0x80494700 (bl at +0x41c0, per view; env/env_update.cpp's hook of the same name).
//
// Per view, from the shadow quality object Q ([scene+0xb30]) and the camera block C (the view's camera + 0x60):
//   - Q+0x24's bits 13 / 17 / 18 are normalised (17 forces 18; without 13, 18 is cleared);
//   - the focus record's ratio V+4 = clamp01(g_83e609e8 + g_83e60778 · C+0x1dc) (printed as "Fovy:%f(%f)");
//   - with the depth range valid (R+0x608 & 0x21 == 1) and Q+0x24 bit 2: four clip planes of the camera into
//     [K+0x19e0] (0x14 each: plane, enable byte); the enable bytes of planes 0..3 = that condition, 3..5 = 0;
//   - the splits: s0 = min(Q+0xd4, max(near, Q+0xd0)) (bit 3: near = min(cascade +0x7220, R+0xca8) − Q+0xd8),
//     s1 = min(focus, Q+0x9c) + Q+0xa4 · (bit 13 ? 0.5 : Q+0xa8), far = max(s1 + Q+0xbc, min(Q+0xb0 − Q+0xc0 + offset,
//     C far)) + Q+0xc0 with Q+0xb0 = lerp(Q+0xb4 or +0xb8, Q+0xb4, V+4), s2 = s1 + (far − s1) · Q+0xdc;
//   - the cascade count n = Q+0xe8 − (bit 5 and far < the unclamped far); F+0x250 = clamp(min(n, F+0x388), 1);
//   - the map size: the quality level's halfwords Q+0x78 + 6·level (bit 13 with 18: +0x7c (and the ratio
//     clamp01(g_83e60340 + g_83e6046c · C+0x1dc)), else +0x78), times the ResoScale (bit 23, level != 2:
//     lerp(1, Q+0xfc, clamp01((V+8 − Q+0x100) / (Q+0x104 − Q+0x100)))), rounded up to 8: Q+0xe0 / +0xe4, F+0x408,
//     F+0x428 (from Q+0xe4);
//   - the per-view cascade layout: V+0xc / +0xd, F+0xaea (the target's layers per slice) and F+0xae8 bit 2 (the target
//     slices by it): 2 or 3 with bits 14 / 21 / 15 / 16, else n; the same two into the B28 record (+0x1d0, +0x1cc);
//   - for k < n: [F+0x330][k] = the split k, [F+0x378][k] = the word Q+0x30 + 0x14·k, the record k's matrix calc type
//     (+0x70) = g_83f0f780[bit 7 clear (k = 0) / bit 6 clear (k > 0)] = 0 or 1, and the cascade skip limit
//     K+0xd88 + 8k = lerp(Q+0xf4, Q+0xf8, Q+0xf0) (README row 30: this is its per-frame writer; the depth shadow
//     set's init writes the config's value once); [F+0x330][F+0x250] = far;
//   - Q+0x20 == 1: f_80494020 (F+0x398) and Q+0xe8 = 1, else Q+0xe8 = 3;
//   - view 0 with Q+0x24 bit 0: the debug prints (f_80037f60 into a stack string: no other effect).
//
// Readers (C: the field offsets): F+0x330 / +0x378 / +0x250 sun_shadow_view_update and the cascade ranges
// (SunShadowView::cascade_near / near_far_margin / cascade_count); the record's +0x70 sun_shadow_cascade_setup
// (CascadeFitRecord::matrix_calc_type); K+0xd88 + 8k cull_cpu_shapes' cascade tests (cull::ShadowContext::
// cascade_skip_limit, CascadeLimit::refvalue_threshold); F+0x408 / +0x428 / +0xae8 / +0xaea pass_sun_shadow_cascade
// (ShadowTarget width / height / flags_750 / layers_per_slice at target +0x70 / +0x90 / +0x750 / +0x752). U: the
// readers of [K+0x19e0], F+0x508, Q+0xb0 / +0xc8 / +0xe0, V+0xc / +0xd and the B28 record's +0x1cc / +0x1d0.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hr::port::shadow {

/// A clip plane of the sun shadow ([K+0x19e0] + 0x14·i, count K+0x19d8; an index at or past the count takes entry 0)
struct SplitClipPlane {
    float plane[4] = {};                  // +0x00: (nx, ny, nz, d)
    uint8_t enabled = 0;                  // +0x10: 1 with the depth range valid and Q+0x24 bit 2
    uint8_t unk_11[3] = {};
};
static_assert(sizeof(SplitClipPlane) == 0x14 && offsetof(SplitClipPlane, enabled) == 0x10);

/// A cascade record as this function sees it ([F+0x390] + 0x628·k; CascadeFitRecord's engine layout)
struct SplitCascadeRecord {
    uint8_t unk_0[0x70] = {};
    int32_t matrix_calc_type = 0;         // +0x70: g_83f0f780[...]: 0 or 1
    uint8_t unk_74[0x628 - 0x74] = {};
};
static_assert(sizeof(SplitCascadeRecord) == 0x628 && offsetof(SplitCascadeRecord, matrix_calc_type) == 0x70);

/// A sun shadow F ([K+0xd60] + 0x15d0·view; the exact layout of the fields used)
struct SplitSunShadow {
    uint8_t unk_0[0x250] = {};
    int32_t cascade_count = 0;            // +0x250: clamp(min(n, record_count), 1) (signed)
    uint8_t unk_254[0x330 - 0x254] = {};
    float* splits = nullptr;              // +0x330: the split distances, n + 1 used
    uint8_t unk_338[0x378 - 0x338] = {};
    uint32_t* margins = nullptr;          // +0x378: per cascade, the words Q+0x30 + 0x14·k (floats copied as bits)
    uint8_t unk_380[0x388 - 0x380] = {};
    uint32_t record_count = 0;            // +0x388
    uint8_t unk_38c[4] = {};
    SplitCascadeRecord* records = nullptr;   // +0x390
    uint8_t target[0x408 - 0x398] = {};   // +0x398: the render target object (f_80494020's x0)
    int32_t map_width = 0;                // +0x408 (target +0x70): the map size, rounded up to 8
    uint8_t unk_40c[0x428 - 0x40c] = {};
    int32_t map_height = 0;               // +0x428 (target +0x90): (Q+0xe4 + 7) & ~7
    uint8_t unk_42c[0x508 - 0x42c] = {};
    int32_t cascade_count_508 = 0;        // +0x508 (target +0x170): n (reader U)
    uint8_t unk_50c[0xae8 - 0x50c] = {};
    uint8_t target_flags = 0;             // +0xae8 (target +0x750): bit 2 = the layout is forced (2 or 3 per slice)
    uint8_t layer_count = 0;              // +0xae9 (target +0x751)
    uint8_t layers_per_slice = 0;         // +0xaea (target +0x752): the per-view cascade layout
    uint8_t unk_aeb[0x15d0 - 0xaeb] = {};
};
static_assert(offsetof(SplitSunShadow, cascade_count) == 0x250 && offsetof(SplitSunShadow, splits) == 0x330 &&
              offsetof(SplitSunShadow, margins) == 0x378 && offsetof(SplitSunShadow, record_count) == 0x388 &&
              offsetof(SplitSunShadow, records) == 0x390 && offsetof(SplitSunShadow, target) == 0x398 &&
              offsetof(SplitSunShadow, map_width) == 0x408 && offsetof(SplitSunShadow, map_height) == 0x428 &&
              offsetof(SplitSunShadow, cascade_count_508) == 0x508 &&
              offsetof(SplitSunShadow, target_flags) == 0xae8 && offsetof(SplitSunShadow, layers_per_slice) == 0xaea &&
              sizeof(SplitSunShadow) == 0x15d0);

/// The calc context K ([Q+8]; ModelScene: the shadow module A is K+0xae0, so K+0xd58 / +0xd60 / +0xd88 are A+0x278 /
/// +0x280 / +0x2a8)
struct SplitContext {
    uint8_t unk_0[0xd58] = {};
    uint32_t shadow_count = 0;            // +0xd58 (A+0x278): a view at or past it uses shadow 0
    uint8_t unk_d5c[4] = {};
    SplitSunShadow* shadows = nullptr;    // +0xd60 (A+0x280)
    uint8_t unk_d68[0xd88 - 0xd68] = {};
    float cascade_skip_limit[2 * 16] = {};   // +0xd88 + 8k (A+0x2a8 + 8k): [2k] is the limit of cascade k
                                          // ([2k + 1] is CascadeLimit::matrix_calc_type, not written here)
    uint8_t unk_e08[0x19d8 - 0xe08] = {};
    uint32_t clip_plane_count = 0;        // +0x19d8
    uint8_t unk_19dc[4] = {};
    SplitClipPlane* clip_planes = nullptr;   // +0x19e0
};
static_assert(offsetof(SplitContext, shadow_count) == 0xd58 && offsetof(SplitContext, shadows) == 0xd60 &&
              offsetof(SplitContext, cascade_skip_limit) == 0xd88 && offsetof(SplitContext, clip_plane_count) == 0x19d8 &&
              offsetof(SplitContext, clip_planes) == 0x19e0);

/// A per-view focus record of Q ([Q+0x18] + 0x10·view; env::SunViewRecord)
struct SunFocusView {
    float focus = 0;                      // +0x0: the focus distance (scene_env_procedural_update copies view_focus_smooth's
                                          // per-view +0)
    float fovy_ratio = 0;                 // +0x4: written: clamp01(g_83e609e8 + g_83e60778 · C+0x1dc)
    float shadow_ratio = 0;               // +0x8: "ShadowRatio" (the env update writes 1.0); the ResoScale's input
    uint8_t layout = 0;                   // +0xc: written: the cascade layout (2, 3 or n)
    uint8_t layout_copy = 0;              // +0xd: written: the same
    uint8_t flags = 0;                    // +0xe: bit 0 cleared here; bit 1 (env SunViewFlag::kUnk1) forces 2 with bit 21
    uint8_t unk_f = 0;
};
static_assert(sizeof(SunFocusView) == 0x10 && offsetof(SunFocusView, flags) == 0xe);

/// Q+0x24 (a 32-bit word; bit 23 is read as byte +0x26 bit 7)
namespace SplitFlag {
constexpr uint32_t kDebugPrint = 1u << 0;     // view 0: the debug prints
constexpr uint32_t kClipPlanes = 1u << 2;     // the camera clip planes (with the depth range valid); also their prints
constexpr uint32_t kDepthNear = 1u << 3;      // the near is min(cascade +0x7220, R+0xca8) − Q+0xd8
constexpr uint32_t kDropLast = 1u << 5;       // a far below the unclamped far drops the last cascade
constexpr uint32_t kType1First = 1u << 7;     // cascade 0's matrix calc type 0 (else 1)
constexpr uint32_t kType1Rest = 1u << 6;      // cascades 1.. type 0 (else 1)
constexpr uint32_t kHalfOffset = 1u << 13;    // Q+0xb8 for the far lerp, 0.5 for the s1 offset
constexpr uint32_t kForce2 = 1u << 14;
constexpr uint32_t kForce3 = 1u << 15;
constexpr uint32_t kForce2Level = 1u << 16;   // with bits 13 and 18, the quality level != 2
constexpr uint32_t kForce17 = 1u << 17;
constexpr uint32_t kLowRes = 1u << 18;        // with bit 13: the map size from Q+0x7c (and the second fovy ratio)
constexpr uint32_t kForce2Soft = 1u << 21;    // forced 2 when V+0xe bit 1 or Q+0x98 >= 0.5
constexpr uint32_t kResoScale = 1u << 23;     // the ResoScale from V+8
}  // namespace SplitFlag

/// The shadow quality object Q ([scene+0xb30]; env::Sun). The exact layout of the fields used.
struct SunShadowQuality {
    uint8_t unk_0[8] = {};
    SplitContext* context = nullptr;      // +0x08: K (null: nothing)
    uint32_t view_count = 0;              // +0x10: an index at or past it takes view 0
    uint8_t unk_14[4] = {};
    SunFocusView* views = nullptr;        // +0x18
    uint8_t view_update = 0;              // +0x20: 1: f_80494020 on F+0x398 and Q+0xe8 = 1 (else 3)
    uint8_t quality_level = 0;            // +0x21: the map size row (2: no forced 2 by bit 16, no ResoScale)
    uint8_t unk_22[2] = {};
    uint32_t flags = 0;                   // +0x24: SplitFlag
    uint8_t unk_28[8] = {};
    uint8_t cascade_params[0x78 - 0x30] = {};   // +0x30 + 0x14·k: the margin word of cascade k (k <= 2 in the game,
                                          // k = 3 in the test: +0x6c)
    uint16_t map_size[3][3] = {};         // +0x78 + 6·level: (high, low, low-res); a level past 2 reads on
    uint8_t unk_8a[2] = {};
    float light_direction[3] = {};        // +0x8c (the env update)
    float softness = 0;                   // +0x98: "Softness"
    float focus_max = 0;                  // +0x9c
    uint8_t unk_a0[4] = {};
    float focus_offset_scale = 0;         // +0xa4
    float focus_offset = 0;               // +0xa8 ("Offset" is the clamped focus − Q+0xac)
    float focus_base = 0;                 // +0xac
    float far_lerped = 0;                 // +0xb0: written: lerp(far_start, far_end, V+4)
    float far_end = 0;                    // +0xb4
    float far_start_half = 0;             // +0xb8: the start with kHalfOffset (else far_end)
    float far_min_offset = 0;             // +0xbc
    float far_margin = 0;                 // +0xc0
    uint8_t unk_c4[4] = {};
    float far_max = 0;                    // +0xc8: written: max(far, far_end)
    uint8_t unk_cc[4] = {};
    float near_min = 0;                   // +0xd0
    float near_max = 0;                   // +0xd4
    float depth_near_offset = 0;          // +0xd8
    float mid_split = 0;                  // +0xdc: s2 = s1 + (far − s1) · it
    uint64_t map_size_out = 0;            // +0xe0: written: the map size (low word) and the same rounded (high word)
    int32_t cascade_count = 0;            // +0xe8: read as n's base, then written (1 or 3)
    float clip_offset = 0;                // +0xec: the planes' distance FLT_MAX − it
    float screen = 0;                     // +0xf0: "Screen": the skip limit's lerp factor
    float skip_limit_start = 0;           // +0xf4
    float skip_limit_end = 0;             // +0xf8
    float reso_scale_min = 0;             // +0xfc
    float reso_ratio_start = 0;           // +0x100
    float reso_ratio_end = 0;             // +0x104
};
static_assert(offsetof(SunShadowQuality, context) == 0x8 && offsetof(SunShadowQuality, view_count) == 0x10 &&
              offsetof(SunShadowQuality, views) == 0x18 && offsetof(SunShadowQuality, view_update) == 0x20 &&
              offsetof(SunShadowQuality, quality_level) == 0x21 && offsetof(SunShadowQuality, flags) == 0x24 &&
              offsetof(SunShadowQuality, cascade_params) == 0x30 && offsetof(SunShadowQuality, map_size) == 0x78 &&
              offsetof(SunShadowQuality, light_direction) == 0x8c && offsetof(SunShadowQuality, softness) == 0x98 &&
              offsetof(SunShadowQuality, focus_max) == 0x9c && offsetof(SunShadowQuality, focus_offset_scale) == 0xa4 &&
              offsetof(SunShadowQuality, far_lerped) == 0xb0 && offsetof(SunShadowQuality, far_margin) == 0xc0 &&
              offsetof(SunShadowQuality, far_max) == 0xc8 && offsetof(SunShadowQuality, near_min) == 0xd0 &&
              offsetof(SunShadowQuality, mid_split) == 0xdc && offsetof(SunShadowQuality, map_size_out) == 0xe0 &&
              offsetof(SunShadowQuality, cascade_count) == 0xe8 && offsetof(SunShadowQuality, clip_offset) == 0xec &&
              offsetof(SunShadowQuality, reso_ratio_end) == 0x104 && sizeof(SunShadowQuality) == 0x108);

/// The view camera's block C (camera + 0x60, the env update's camera_60; exact layout of the fields used)
struct SplitCamera {
    uint8_t unk_0[0xd8] = {};
    float view[3][4] = {};                // +0xd8: 3x4 rows (the clip planes' source)
    uint8_t unk_108[0x1c8 - 0x108] = {};
    float near_z = 0;                     // +0x1c8: "CamNear"
    float far_z = 0;                      // +0x1cc: "DepthMax"
    float fovy = 0;                       // +0x1d0: radians ("Fovy" prints it × 57.29578)
    uint8_t unk_1d4[8] = {};
    float fovy_param = 0;                 // +0x1dc: the fovy ratios' input
    float screen_scale = 0;               // +0x1e0: the cascade print's numerator
};
static_assert(offsetof(SplitCamera, view) == 0xd8 && offsetof(SplitCamera, near_z) == 0x1c8 &&
              offsetof(SplitCamera, fovy) == 0x1d0 && offsetof(SplitCamera, fovy_param) == 0x1dc &&
              offsetof(SplitCamera, screen_scale) == 0x1e0);

/// The shadow record's area at R+0x608 (the env update's cascade_area; x3, may be null)
struct SplitDepthRange {
    uint32_t flags = 0;                   // R+0x608: & 0x21 == 1: the depth range is valid ("depth valid")
    uint8_t unk_4[0x6a0 - 4] = {};
    float depth_max = 0;                  // R+0xca8
};
static_assert(offsetof(SplitDepthRange, depth_max) == 0x6a0);

/// The env cascade record ([[scene+0xb28]+0x18] + 0x7408·view; x4): only +0x7220 is read (with kDepthNear)
struct SplitDepthSource {
    uint8_t unk_0[0x7220] = {};
    float depth = 0;                      // +0x7220
};

/// A record of the B28 object ([[frame+0x1b28]+0x228] + 0x790·view)
struct SplitB28Record {
    uint8_t unk_0[0x1cc] = {};
    uint32_t layout_copy = 0;             // +0x1cc: V+0xd
    uint32_t layout = 0;                  // +0x1d0: V+0xc
    uint8_t unk_1d4[0x790 - 0x1d4] = {};
};
static_assert(offsetof(SplitB28Record, layout_copy) == 0x1cc && sizeof(SplitB28Record) == 0x790);

/// [frame+0x1b28] (x5, may be null)
struct SplitB28 {
    uint8_t unk_0[0x220] = {};
    uint32_t record_count = 0;            // +0x220
    uint8_t unk_224[4] = {};
    SplitB28Record* records = nullptr;    // +0x228
};
static_assert(offsetof(SplitB28, records) == 0x228);

/// The debug prints' formats (f_80037f60's x2)
enum class SplitPrint : uint32_t {
    kInput = 0,     // 0x83e08288 "Input CamNear:%.2f DepthMin/Max:%.2f %.2f\nFocus:%.2f (Offset:%.2f) Softness:%f
                    // ShadowRatio:%f": d0..d6
    kFovy = 1,      // 0x83dc6ae7 "Fovy:%f(%f) ResoScale:%f Resolution:%d\nScreen:%f": w3, d0..d3
    kCascade = 2,   // 0x83cef06d "Cascade:%d [%.3f] - [%.3f] - [%.3f] - [%.3f]\n%f %f %f %f  %s": w3, d0..d7, x4
                    // (1: "depth valid" 0x83d39671, 0: g_83cfdd43, the empty string)
    kPlane = 3,     // 0x83d7a4f2 "%d:(%f %f %f)(%f)": w3, d0..d3
};

// ---- hooks ----------------------------------------------------------------------------------------------------

/// f_80494020 (F+0x398): the target's descriptor refresh (copies a global view description and re-registers it;
/// no draw). env::d60_record_update is the env port's name for the same call.
void split_target_refresh(uint8_t* target);
/// f_80037f60 (sp, _, format, w3, x4, d0..d7): formats into a stack string the code then terminates and drops.
/// `d` holds the doubles the format reads (count by format), `i` w3, `s` x4's choice.
void split_debug_print(SplitPrint format, int32_t i, uint32_t s, const double d[8]);

// ---- the port -------------------------------------------------------------------------------------------------

/// sun_shadow_split_update 0x80492370: (Q, view index, C, R+0x608 or null, the env cascade record, B28 or null)
void sun_shadow_split_update(SunShadowQuality& q, uint32_t view_index, const SplitCamera& camera,
                             const SplitDepthRange* depth_range, const SplitDepthSource& depth_source, SplitB28* b28);

}  // namespace hr::port::shadow
