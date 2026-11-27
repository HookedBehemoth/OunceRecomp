// The scene clocks (a composition of six engine fragments); the overview is in view/scene_clocks.h.
#include "port/view/scene_clocks.h"

#include "port/a64.h"

namespace hr::port::view {

void scene_clocks_init(SceneClocks& s) {
    // 0x80c7dbc0 mov w8, #0x42f00000; 0x80c7dbc8..0x80c7dbd4 str x8 at +0x3bd8, +0x3be0, +0x3be8, +0x3bf0: each a
    // 64-bit store, P (low word) = 120.0f, t (high word) = 0
    const float p = f32_from_bits(0x42f00000u);
    for (Clock& c : s.clocks) {
        c.period = p;
        c.time = f32_from_bits(0);
    }
}

void scene_clocks_periods_set(SceneClocks& s) {
    s.clocks[0].period = f32_from_bits(0x44160000u);   // 0x80dd91a8: 600
    s.clocks[1].period = f32_from_bits(0x45610000u);   // 0x80dd91b0: 3600
    s.clocks[2].period = f32_from_bits(0x4852f000u);   // 0x80dd91bc: 216000
}

bool scene_clocks_scale_set(SceneClocks& s, uint8_t b_e20, uint32_t w1_flag) {
    if (!(b_e20 >> kResolutionUpdateBit & 1)) return false;                                         // 0x831f3204
    const float scale = (w1_flag & kTimeStopFlag) ? f32_from_bits(0) : 1.0f;                 // 0x831f323c, 0x831f324c fcsel
    const uint32_t w = s.flags;                                                  // 0x831f325c
    s.time_scale = scale;                                                             // 0x831f3260
    s.flags = w | SceneClockFlag::kScaleSet;                                                       // 0x831f3264..0x831f3268
    return true;
}

namespace {

// One clock's update: 0x8034de80..0x8034de90 (clock 0) and its wrap loop 0x8034ebfc..0x8034ec08; clocks 1..3 the
// same at +8i (0x8034de94.., 0x8034deb0.., 0x8034decc..; loops 0x8034ec10.., 0x8034ec24.., 0x8034ec38..)
void advance_one(Clock& c, float step) {
    float t = step + c.time;          // fadd s1, s0, s1
    const float p = c.period;
    c.time = t;                       // str s1 (before the branch)
    // fcmp p, #0.0; fccmp p, t, #2, gt; b.ls: taken when p > 0 and p <= t (ordered); otherwise nzcv = 2 (not ls)
    if (p > 0.0f && p <= t) {
        do {
            t = t - p;                // fsub s1, s1, s2
        } while (p <= t);             // fcmp s2, s1; b.ls
        c.time = t;
    }
}

}  // namespace

void scene_clocks_advance(SceneClocks& s, float frame_step) {
    // 0x8034de54..0x8034de68: the scale is 0 (movi d0, #0 at 0x8034ec4c) when b[+0x3b14] bit 0 is set and
    // b[+0x3b18] bit 5 is clear; else f[+0x3b3c] (0x8034de6c)
    float scale;
    if ((s.flags & SceneClockFlag::kStopStep) && !(s.flags_3b18 >> SceneClockFlag::kStopStepOverrideBit & 1)) scale = f32_from_bits(0);
    else scale = s.time_scale;
    const float step = frame_step * scale;   // 0x8034de78 fmul s0, s8, s0
    s.frame_step = step;                          // 0x8034de7c
    for (Clock& c : s.clocks) advance_one(c, step);
    s.step_copy_35c0 = step;                          // 0x8034dee8
    s.step_copy_d10 = step;                           // 0x8034deec
    s.step_copy_1b30 = step;                          // 0x8034def0
}

}  // namespace hr::port::view
