// Verified against 0x80494700 .. 0x804947dc, 0x80494a38 .. 0x80494a50, 0x804950cc .. 0x804950d4, 0x804956c4 .. 0x80495734, 0x80498b14 .. 0x80498b44 by line on 2026-11-27: 0 deviations fixed
//   (the second f_80499730 of loop 1 runs in the game after the group selection, here before: the getter only
//   reads, so the order has no effect. Block coverage of the whole 0x80494700..0x8049972c: every block is ported
//   by one of the files listed below except the type statics' guard-init blocks (__cxa_guard_acquire / release
//   around `static = g_84c9dbd8 + 0x10` etc., e.g. 0x80497624, 0x804976c4, 0x80499404..), which run once and do
//   not change results)
// scene_env_procedural_update 0x80494700..0x8049972c (5131 instructions, 947 blocks, the cold ones included), whole:
// the per-view environment update that fills the item [scene+0x990] + view*0x8d0 (c6 gsys_environment is
// item+0x1f0.., the procedural struct item+0x20..) and the scene / frame state around it.
//
//   a0 = the scene environment (x19); a1 = {q+0 frame (x24), q+8 view (x25), w+0x10 phase}; idx = b[view+8] (x22)
//   phase 0  0x804947a8..0x80498b14 (the item; this file in call order, the sub-steps in their own files):
//            volume_fog_update, fluid_update, water_surface_sim_update (hooks)
//            env_procedural_sky_copy / env_procedural_sky_fog            hr/port/env_procedural_sky.cpp
//            env_procedural_inputs                                       hr/port/env_procedural_inputs.cpp
//            loop 1 (env_procedural_light_slots over f_80499730(P))      hr/port/env_procedural_light_slots.cpp
//            env_procedural_handle_section (loop 2, height map, flags)   hr/port/env_procedural_handle_section.cpp
//            env_procedural_fog_light / _defaults / _records (loop 3), the second handle and loop 4, _blend, _store
//                                                                        hr/port/env_procedural_fog_sets.cpp
//            env_procedural_tail_a                                       hr/port/env_procedural_tail.cpp
//            env_procedural_player_wind                                  hr/port/env_procedural_player_wind.cpp
//            env_procedural_tail_b                                       hr/port/env_procedural_tail.cpp
//   phase 1  0x804950cc..0x80495418  env_procedural_phase1               hr/port/env_procedural_phases.cpp
//   phase 2  0x80494fa0..0x804950c8  env_procedural_phase2
//   phase 3  0x80494764..0x804947a0  tail call f_80492e10([scene+0xb60], frame, view)
//   phase 4  0x804956c4..0x80495730  f_80493d90([scene+0xba0], view, item q+8, item q+0x10); then, when
//            [scene+0xc10] is set, tail call f_80499dd0([c10], idx)
//   any other phase: nothing (0x8049474c..0x80494760, 0x804950d0, 0x804956c8)
//
// Caller: scene_env_state 0x80494360 (bl at 0x8049438c, when w[a1+0x14] == 0; C).
// The parameter walks and getters: hr/port/env_param_walk.{h,cpp}; the handle: hr/port/env_param_handle.{h,cpp};
// the hooks: hr/port/env_hooks.h; the structs: hr/port/env_types.h.
//
// Where hr's hand code differs (hr/scene_inputs.cpp BlankScene::environment, hr/scene_inputs.cpp:548-559, called
// from BlankScene::block at :277): it writes layout::kProceduralDefaults and, only when player_wind.have, the
// player position (+0x230..+0x23c), b68[8] (+0x240..), the wind (+0x260..+0x26c) and +0x2a0..+0x2ac (eb4, eb4/24,
// the wind clock, G+0x2ac). hrhost/mirror_draw.cpp:623 builds a BlankScene without player_wind (only zoo sets it:
// zoo/scene.cpp:140, zoo/main.cpp:2026), so those words stay at the defaults (0). hr has no counterpart of the
// rest of this function (the sky copy, the light slots, the fog sets, the shadow words).
#pragma once

#include <cstdint>

#include "port/env_types.h"

namespace hr::port {

struct EnvProcArgs {
    EnvFrame* frame = nullptr;   // a1+0
    EnvView* view = nullptr;     // a1+8
    int32_t phase = 0;           // a1+0x10
};

void env_procedural_update(EnvScene& scene, const EnvProcArgs& a, const EnvGlobals& globals);

}  // namespace hr::port
