// Verified against 0x80c7dbc0 .. 0x80c7dbd4, 0x80dd9190 .. 0x80dd91e8, 0x831f3200 .. 0x831f3268, 0x8034db40 .. 0x8034db44, 0x8034de54 .. 0x8034def4, 0x8034ebfc .. 0x8034ec50 by line on 2026-11-27: 0 deviations fixed
//   Complete set (`re field` on +0x3bd8..+0x3bf4, +0x3b3c, +0x3b40): the times +0x3bdc/e4/ec/f4 are stored only by
//   dynres_a (and the 64-bit init stores of job_list_build_b); the periods only by job_list_build_b and
//   scene_clocks_periods_set; the scale only by scene_resolution_update; the step only by dynres_a. The other
//   functions that store at these offsets (f_80eb1e80, gfx_param_nodes_ctor, f_8221f140, f_83612300, f_80d35200,
//   f_8112d570, f_833c4fa0, f_833c6d70) write other objects (other strides / layouts: e.g. f_80eb1e80's 0x30-byte
//   records at +0x3ae8.., gfx_param_nodes_ctor's byte at +0x3c40, f_83612300's 0x20-stride stores).
//   (f_80dd9190 is now labeled scene_clocks_periods_set.)
// The four scene clocks whose phases are c3 m3 (+0x140..+0x14c): their start, their periods, their time scale and
// their advance each frame. hr/port/view_block.cpp writes the phases t_i / P_i into each view's c3.
//
// Pieces (all C unless marked):
//   view_clocks_init           job_list_build_b 0x80c7bd00, at 0x80c7dbc0..0x80c7dbd4: (P, t) = (120, 0) for all four
//                              (str x8 = 0x0000000042f00000: the low word P = 120.0f, the high word t = 0).
//   view_clocks_periods_set    f_80dd9190 0x80dd9190..0x80dd91e8 (whole): P0..P2 = 600, 3600, 216000; P3 stays 120,
//                              the times are not touched. A pipeline hook listener (event 0x1ca659b9), registered by
//                              gfx_module_init_register at 0x80eeb508..0x80eeb51c; the event's argument E has the
//                              scene at E+8 and a kind at w[E+0x18] (1: f_80dd91f0(scene, [E]), 0:
//                              texdata_model_procedural(scene, [E]); both hooks, they do not touch the clocks (I)).
//   view_clocks_scale_set      scene_resolution_update 0x831f3200, at 0x831f3200..0x831f3268: the scale
//                              S+0x3b3c = 0 when its w1 bit 0 is set, else 1.0; S+0x3b14 |= 0x2000. Runs only when
//                              b[a0+0xe20] bit 1 (a0 = gfx_system+0x1e8). w1 is a game flag that gfx_system_update
//                              0x831dff74..0x831e001c looks up (hash 0x130efc1f in the flag table [x20+8]): U which
//                              flag (I: a time-stop / pause flag).
//   view_clocks_advance        dynres_a 0x8034dac0, job 2 (w22 == 2: 0x8034db40 -> B52), 0x8034de54..0x8034def4 and
//                              the four wrap loops 0x8034ebfc..0x8034ec48, 0x8034ec4c (whole job).
//
// The frame step input F (dynres_a's s0 = s8): job_calc_runner 0x800998a0 passes its own s0 (0x800998e0, 0x8009990c),
// which job_scheduler loads from [g_84ea2de0]+0xa68 (0x8008125c; x27 = [g_84ea2de0] at 0x8008089c, I that x27 still
// holds it there). [g_84ea2de0] is the gsys SystemTask (f_836ce730 stores it); its +0xa68 is written by f_80528c10
// (0x80528c34..0x80528c3c, a vtable entry at 0x84c844d8: f[a1+4] of its argument; U what a1 is). The other two
// `str s, [.., #0xa68]` in the executable are other objects (0x8109cd08 a global, 0x835a4504 a local struct).
// I: F is the frame delta in 30 Hz frames: in compare_1500 the game's phases are exactly 286/600 and 1486/3600, so
// T = 1486.0, a whole number of unit steps at present 1500.
//
// Fields (offset on the scene S, owner):
//   S+0x3b14 w  flags: bit 0 (and b[S+0x3b18] bit 5) gate the step to 0; bit 13 set by view_clocks_scale_set   U (scene)
//   S+0x3b18 w  flags: bit 5                                                                                   U (scene)
//   S+0x3b3c f  the time scale (0 or 1)                                                                      written here
//   S+0x3b40 f  the frame step (F * scale)                                                                   written here
//   S+0x3bd8 + 8i f  P_i, S+0x3bdc + 8i f  t_i                                                               written here
//   S+0x35c0 f, S+0xd10 f, S+0x1b30 f  copies of the frame step                                              written here
//
// The hr hand code has no clocks: hr/scene_inputs.cpp:367 writes SceneInputs::clocks (hr/scene_inputs.h:291), which is
// a zoo sample's captured phases (zoo/scene.cpp:129, zoo/main.cpp:2025) or 0; it never advances them.
#pragma once

#include <cstdint>

namespace hr::port {

/// One clock: S+0x3bd8 + 8i (P, the period) and S+0x3bdc + 8i (t, the time)
struct ViewClock {
    float period = 0;   // +0
    float time = 0;     // +4
};

/// The scene fields the clocks use (offsets on the scene object, the one at R+0x38 of [g_84ca9cc0])
struct ViewClockScene {
    uint32_t w3b14 = 0;   // S+0x3b14 (flags; read as bytes b[+0x3b14] bit 0, set as a word bit 13)
    uint32_t w3b18 = 0;   // S+0x3b18 (flags; read as b[+0x3b18] bit 5)
    float f3b3c = 0;      // S+0x3b3c the time scale
    float f3b40 = 0;      // S+0x3b40 the frame step
    ViewClock clocks[4];  // S+0x3bd8
    float f35c0 = 0;      // S+0x35c0 (copy of the step)
    float fd10 = 0;       // S+0xd10 (copy of the step)
    float f1b30 = 0;      // S+0x1b30 (copy of the step)
};

/// job_list_build_b 0x80c7dbc0..0x80c7dbd4: all four clocks (120, 0)
void view_clocks_init(ViewClockScene& s);

/// f_80dd9190 0x80dd91a4..0x80dd91bc: P0 = 600, P1 = 3600, P2 = 216000 (the scene is [E+8] of the event argument)
void view_clocks_periods_set(ViewClockScene& s);

/// scene_resolution_update 0x831f3200..0x831f3268: when b[a0+0xe20] bit 1 (gate_e20), the scale = flag ? 0 : 1 and
/// w3b14 |= 0x2000. Returns false when the gate stops the function there (0x831f412c)
bool view_clocks_scale_set(ViewClockScene& s, uint8_t b_e20, uint32_t w1_flag);

/// dynres_a job 2 (0x8034de54..0x8034def4): step = F * scale (F * 0 when b[S+0x3b14] bit 0 is set and b[S+0x3b18]
/// bit 5 is clear), t_i += step, then t_i -= P_i while P_i > 0 and P_i <= t_i; the step copies
void view_clocks_advance(ViewClockScene& s, float frame_step);

}  // namespace hr::port
