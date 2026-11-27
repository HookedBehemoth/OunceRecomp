// UNVERIFIED (line verification pending; tested by emulation: hr/port/tests/job_phases)
// The schedulers' per-view phase: job_phase_per_list 0x800766e0..0x80076b44 (L), whole. job_scheduler 0x8007fe60 calls
// it for each layer of the manager ([g_84ea2780]+0x38, count +0x30) under the graphics node's phase bit 8 (with the
// node's word bit 4), and job_scheduler_virtual 0x80083960 the same (one function, two callers).
//
// For each view element E of L (0x5548 bytes at [L+0x138], count w[L+0x130]) with E+0x54dc bit 0, the thread claims
// indices from E's counter ([L+0x3c48] + 8 · (b[E+8] below w[L+0x3c40], else 0), ldadd w, 1) until one is above 0x2a
// (each claim after the first follows the index's work and is followed by nn::os::YieldThread). Index i:
//   0   ubo_view_small_block_write (E+0x3160)
//   1   X = [L+0x1af0] != 0, b[[L+0x1aa0]+0x900] == 1, w[X+0x2468] != 0, w[X+0x246c] == 2 or above 3, ldrsw X+0xbd8
//       != 0: f_8035f5c0 (item, b[E+8], cam, cam+0x1a8, cam+0x248, s0..s3 = cam+0x228..+0x234) for each item of
//       [X+0xbe0], cam = [E+0x18] + 0x480 · b[E+0x54e0]
//   2   view_slots_shadow_bind (L+0xae0, E)
//   3   f_807f6630 (L+0xae0, E); then with [L+0x3100] and b[[L+0x2f08]+0x5e0] == 1: f_835a4690 ([L+0x3100], b[E+8],
//       cam, cam+0x1a8, cam+0x248, s0..s3 = cam+0x228..), cam = [E+0x18]
//   4   f_8027d960 (L, E) (it writes E+0x54d8 and the config entries' +4 words that f_80553cd0 reads), then
//       f_80553cd0 (L, E) (render/pass_setup.h view_passes_create), then the view's config entry (C = [L+0x1b70] read
//       after the call, entry b[E+8] below C+8, else 0): +0x1c8 bit 4 = L+0x3b16 bit 3 ? the view's queue set's
//       (E+0x54df below L+0x3278, else 0) queue 0 flags bit 1 : 0
//   5   f_8084df50 (L, b[E+8])
//   6   with [L+0x3b70] and b[[L+0x168]+0x680] == 1: f_8360a980 ([L+0x3b70], b[E+8], cam, cam+0x1a8), cam = [E+0x18]
//   7   f_80075c00 (L+0x1a98, E)
//   8   with E+0x54dc bit 2: [L+0x3108] with b[[L+0x2f08]+0x480] == 1: f_835bbce0 ([L+0x3108]); then the probe set X =
//       [L+0x30f0] with b[[L+0x2f08]+0x540] == 1 and ldrsw X+0x12a8 = n != 0: ubo_view_small_block_write
//       ([X+0x12b0] + 0x600 k) for k below n
//   9   f_80802990 (L+0x19e8, E, w[L+0x3b14] bit 5)
//   10  nothing; 11..0x2a: the listener [L+0x3b60] (when set): its vfunc +0x38 called as (obj, 0, L, E, i - 11), or,
//       when that slot is the default ([g_84cda0c8] = 0x83b73f10) and obj+0x70 bit 0, the per-core listener list's
//       walk (dynres_ratio_listener or each node's vfunc +0 with a stack record {0, w[obj+0x68], i - 11}); both are
//       the hook listener_job.
// Not modelled: a negative element count, item count (case 1) or block count (case 8) (the code's loops do not
// end); negative claim indices do nothing, as in the code (cmp w21, #9; b.hi).
//
// Hooks: every call above but f_80553cd0 (PhaseHooks; null: not called). f_80553cd0 runs the port
// (view_passes_create) unless PhaseHooks::view_passes is set (the test's stub). nn::os::YieldThread: PhaseHooks::yield.
// Game-state inputs: L's fields in PassPipeline (render/pass_setup_types.h) and the view elements (E+8, +0x18,
// +0x54dc, +0x54df, +0x54e0); the claim counters (zeroed by job_list_reset). Computed: the claims, the config entries'
// +0x1c8 bit 4 and what view_passes_create computes.
#pragma once

#include <cstdint>

#include "port/render/pass_setup.h"

namespace hr::port::render {

struct PhaseHooks {
    void (*view_block_write)(shadow::ViewElement& e) = nullptr;                           // 0: (E+0x3160)
    void (*item_update)(uint64_t item, uint8_t slot, uint64_t camera) = nullptr;          // 1: f_8035f5c0
    void (*shadow_bind)(PassPipeline& l, shadow::ViewElement& e) = nullptr;               // 2: (L+0xae0, E)
    void (*shadow_update)(PassPipeline& l, shadow::ViewElement& e) = nullptr;             // 3: f_807f6630 (L+0xae0, E)
    void (*object_3100_update)(uint64_t obj, uint8_t slot, uint64_t camera) = nullptr;    // 3: f_835a4690
    void (*view_flags_update)(PassPipeline& l, shadow::ViewElement& e) = nullptr;         // 4: f_8027d960
    void (*view_passes)(PassPipeline& l, shadow::ViewElement& e) = nullptr;               // 4: f_80553cd0 (null: port)
    void (*slot_update)(PassPipeline& l, uint8_t slot) = nullptr;                         // 5: f_8084df50
    void (*object_3b70_update)(uint64_t obj, uint8_t slot, uint64_t camera) = nullptr;    // 6: f_8360a980
    void (*view_update_1a98)(PassPipeline& l, shadow::ViewElement& e) = nullptr;          // 7: f_80075c00
    void (*object_3108_update)(uint64_t obj) = nullptr;                                   // 8: f_835bbce0
    void (*probe_block_write)(uint64_t block) = nullptr;                                  // 8: ubo_view_small_block_write
    void (*view_update_19e8)(PassPipeline& l, shadow::ViewElement& e, uint32_t bit) = nullptr;   // 9: f_80802990
    void (*listener_job)(PassPipeline& l, shadow::ViewElement& e, uint32_t index) = nullptr;     // 11..0x2a
    void (*yield)() = nullptr;                                                            // nn::os::YieldThread
};

/// job_phase_per_list (L): one thread's share of every view element's indices (a single thread claims them all)
void job_phase_per_list(PassPipeline& pipeline, const PhaseHooks& hooks, const PassKeyImage& image,
                        const PassSetupHooks& pass_hooks, const shadow::CascadePassKey* residue);

}  // namespace hr::port::render
