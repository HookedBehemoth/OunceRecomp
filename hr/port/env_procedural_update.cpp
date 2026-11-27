#include "port/env_procedural_update.h"

#include "port/env_hooks.h"
#include "port/env_param_handle.h"
#include "port/env_param_walk.h"
#include "port/env_procedural_fog_sets.h"
#include "port/env_procedural_handle_section.h"
#include "port/env_procedural_inputs.h"
#include "port/env_procedural_light_slots.h"
#include "port/env_procedural_phases.h"
#include "port/env_procedural_player_wind.h"
#include "port/env_procedural_sky.h"
#include "port/env_procedural_tail.h"

namespace hr::port {

namespace {
void phase0(EnvScene& scene, EnvFrame& frame, EnvView& view, uint32_t idx, const EnvGlobals& g) {
    hook_volume_fog_update(scene.q0c50, &frame, &view);             // 0x804947b8
    hook_fluid_update(scene.q0b68, &frame, &view);                  // 0x804947c8
    hook_water_surface_sim_update(scene.q0c58, &frame, &view);      // 0x804947d8

    const uint32_t bc0 = env_procedural_sky_copy(scene, view, idx); // 0x804947dc..0x80494a34
    EnvItem& it = scene.q0990[scene.w0988 > idx ? idx : 0];         // 0x80494a38..0x80494a4c (x28)
    env_procedural_sky_fog(scene, view, it, idx, bc0);              // 0x80494a50..0x80494bb8

    const EnvPlayerEarly early = env_procedural_inputs(scene, it, g);  // 0x80494bbc..0x80494d3c

    // loop 1 (0x80494d40..): f_80499730(P) twice (the second at 0x80494d8c, after the first group is chosen; the
    // getter has no side effect, its result is unused)
    const EnvParamGroup* head = env_param_list_48(scene.q0d28_q150);
    (void)env_param_list_48(scene.q0d28_q150);
    env_procedural_light_slots(it, head);

    const float handle_flag = env_procedural_handle_section(scene, it, g, early.g);  // 0x8049541c..0x80495f0c

    env_procedural_fog_light(scene, it);                            // 0x80495f10..0x804960e0
    EnvFogRecord rec[5];
    env_procedural_fog_defaults(rec);                               // 0x804960e4..0x80496248
    head = env_param_list_48(scene.q0d28_q150);                     // 0x80496250
    (void)env_param_list_48(scene.q0d28_q150);                      // 0x80496290 (unused)
    env_procedural_fog_records(rec, head);                          // loop 3

    if (EnvHandle* h = env_param_handle_acquire(g)) {               // 0x80496654..0x804966b0
        if (h->q150) env_procedural_fog_records(rec, env_param_list_200(h->q150));  // loop 4 (else 0x80497c5c)
        env_param_handle_release(h, g);                             // 0x80497c68
    }
    env_procedural_fog_blend(scene, rec);                           // 0x80497c8c..0x80498094
    env_procedural_fog_store(scene, rec);                           // 0x80498098..0x804980ec

    env_procedural_tail_a(scene, it, handle_flag);                  // 0x804980f0..0x804982bc
    env_procedural_player_wind(scene, frame, it, early);            // 0x804982c0..0x80498350
    env_procedural_tail_b(scene, frame, view, it, idx, g);          // 0x80498354..0x80498b14
}
}  // namespace

void env_procedural_update(EnvScene& scene, const EnvProcArgs& a, const EnvGlobals& g) {
    EnvFrame& frame = *a.frame;
    EnvView& view = *a.view;
    const uint32_t idx = view.u8(8);                                // ldrb w22, [x25, #8]
    const int32_t phase = a.phase;
    if (phase <= 1) {                                               // b.le 0x804947a4
        if (phase == 0) phase0(scene, frame, view, idx, g);
        else if (phase == 1) env_procedural_phase1(scene, frame, view, idx, g);  // 0x804950cc
        return;
    }
    if (phase == 2) {
        env_procedural_phase2(scene, frame, view, idx);             // 0x80494fa0
        return;
    }
    if (phase == 3) {
        hook_f_80492e10(scene.q0b60, &frame, &view);                // 0x804947a0 (tail call)
        return;
    }
    if (phase == 4) {                                               // 0x804956c4
        const EnvItem& it = scene.q0990[scene.w0988 > idx ? idx : 0];
        hook_f_80493d90(scene.q0ba0, &view, it.q08, it.q10);        // ldp x2, x3, [x8, #8]
        if (scene.q0c10) hook_f_80499dd0(scene.q0c10, idx);         // 0x80495730 (tail call)
    }
}

}  // namespace hr::port
