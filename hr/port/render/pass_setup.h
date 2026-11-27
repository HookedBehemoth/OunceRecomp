// UNVERIFIED (line verification pending; tested by emulation: hr/port/tests/pass_setup)
// A view's passes: which pass indices are made, in which order, with which key, and their job entries.
// Types: render/pass_setup_types.h.
//
// view_passes_create = f_80553cd0 0x80553cd0..0x80554418 (L, E), whole; called by job_phase_per_list's case 4
// (render/job_phases.h) once per view element. Its order and gates (S = [L+0x168], D = [L+0x1b60], C = [L+0x1b70],
// C_E its entry for the view slot E+8, clamped to entry 0):
//   1..n  the sun shadow cascades (n = F+0x250, re-read per call; F the view's shadow) when the shadow settings'
//         create_depth_shadow and +0x4e0 are 1, +0x19f8 bit 0 is clear, the view's bit is in A+0x360, and the
//         override shadow (A+0x370 bit 0 for the view A+0x372: shadow A+0x371) resolves to the view's own shadow
//         (both clamped to shadow 0 by the count);
//   0     E+0x54dc bit 2, A+0x234 bit 0, settings +0x520 == 1, A+0xe2c & 3;
//   0xf, 0x11   [L+0x30f8] != 0, [L+0x2f08]+0x560 == 1, E+0x54d9 bit 6;
//   5, 6  D+0x580 == 1 and E+0x54dc bit 4 (6 unless S+0x5a0 bit 0); then with E+0x54dc bit 11 the view's queue set
//         copies queue 5's registered mask into queue 0's;
//   7, 8, 9     (C_E.format +0x510 | +0xaa8) & 0x1f;
//   0xa (S+0x7e0 == 1), 0xb, 0xc   D+0x6e0 == 1, L+0x2ee8 >= 1, [L+0x2ed8] != 0 with its +8 bit 1;
//   0xd   S+0x7e0 == 1;   0xe   D+0x6e0 == 1 and L+0x2ee8 >= 1;   0x15, 0x14   S+0x720 == 1;
//   0x21, 0x22  [L+0x2ed0] != 0 and D+0x740 == 1;   0x13   S+0x760;   0x18, 0x19   S+0x7c0;   0x16, 0x1a   S+0x7e0;
//   0x17  S+0x780;   0x1b, 0x1c, 0x1d   S+0x800 (each == 1);
//   0x1e  C+0x18 bit 2 and C_E+6 bit 1;   0x1f   C+0x18 bits 2, 3 and C_E+6 bit 2;   0x20 always;
//   then the probe set X = [L+0x30f0] ([L+0x2f08]+0x540 == 1, E+0x54dc bit 2): its index list is rebuilt and its two
//   queues' records are cut into job entries (queue_jobs_cut, P = &X+0x258, Q = X+0x48 + 0x100 (i & 1), K = [X+0x250]
//   + 0xc0 (i below X+0x248, else 0)) for i below twice the list count;
//   last the listener [L+0x3b60]'s vfunc +0x48 (obj, 3, L, E) (a hook).
//
// render_pass_desc_init 0x80554440..0x80555990 (L, E, i), whole, with its key builders f_80555e40 (index 0),
// f_80555f00, f_80555c30 (5), f_8360e5f0 / e740 / e870 / e9a0 (7..0xa), f_80b659c0, f_8360e4d0 (0x21, 0x22),
// f_805559f0 (the channel bytes), f_834a7d10, f_8360c100 / f_8353a260 (0xf..0x12), f_8360e020 (0x20's gate),
// f_836c2ce0; the cascade case 1..4 is pass_key_depth_shadow_cascade (shadow/cascade_pass_key.h). The key (its stack
// frame sp+8) gets the defaults, then index i's case (the jump table 0x83f4c2e4); its queue is the view's queue set's
// (E+0x54df, clamped) queue pass_queue_index(i). Registration: the queue has records for the key's item mask and
// L+0x140+i bit 0: the key goes into E's pass entry i (then on); with L+0x3b15 bit 6 and L+0x140+i bit 1 its records
// are cut into job entries (queue_jobs_cut, render/pass_jobs.h; the same instructions, 0x80555118..0x8055530c).
// Bytes of the key no path writes (+0xac..+0xaf, +0xba, +0xbb; and +0x58..+0x6f for the indices whose case leaves
// them: 1..4 write them, the others' cases do too, except the default path of an index above 0x22) are the engine's
// stack: the residue input. Indices above 0x22 are not modelled (the arrays end at 0x22; f_80553cd0 reaches them only
// with a cascade count above 0x22).
//
// Hooks (null: the stated default): f_83613830 (E, 0x13) (the vfx groups' emitter query; default false), the
// listener's vfunc +0x48 (default none). Not modelled: f_805559f0's channel slots outside 0..9 (they would write the
// engine's stack frames; the slots are channel indices).
// Game-state inputs: everything in PassPipeline and the view element (see render/pass_setup_types.h); the image
// constants PassKeyImage. Computed here: the keys, the pass entries, the queues' registered masks (+0x1c, and queue
// 0's copy), the probe list, the job entries and counters.
#pragma once

#include <cstdint>

#include "port/render/pass_setup_types.h"

namespace hr::port::render {

struct PassSetupHooks {
    bool (*vfx_view_has_emitters)(const shadow::ViewElement& view, uint32_t group_bit) = nullptr;   // f_83613830
    void (*listener_event)(const PassPipeline& pipeline, shadow::ViewElement& view, uint32_t event) = nullptr;
};

/// render_pass_desc_init (L, E, i): index i's key, registration and job entries. residue: the key's bytes before
/// (the engine's stack; nullptr: zero)
void render_pass_desc_init(PassPipeline& pipeline, shadow::ViewElement& view, int32_t index, const PassKeyImage& image,
                           const PassSetupHooks& hooks, const shadow::CascadePassKey* residue);

/// f_80553cd0 (L, E): the view's passes in the engine's order (see above). residue as for render_pass_desc_init (the
/// same stack bytes for every call)
void view_passes_create(PassPipeline& pipeline, shadow::ViewElement& view, const PassKeyImage& image,
                        const PassSetupHooks& hooks, const shadow::CascadePassKey* residue);

/// f_805559f0 (X, C, 0): the 10 channel bytes of a key's +0xb0..+0xb9
void target_channels(const TargetFormat& format, const PassConfig& config, uint32_t set, uint8_t out[10]);

/// f_8360e020 (L+0x1b58, E)
bool tone_target_gate(const PassPipeline& pipeline, const shadow::ViewElement& view, const PassSetupHooks& hooks);

}  // namespace hr::port::render
