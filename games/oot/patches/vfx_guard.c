/* Vfx3's GPU work that libs owns: the engine's functions that reach NVN (directly or through nn::gfx), which game code
   calls directly but only from callers already replaced by libs. They must not run: each one stops the game and names
   its caller. Ownership by caller:
   - vfx_draw (from vfx_draw_method) and f_812b9c10 (from vfx_draw_list_build): both callers are reached only from
     draw_method_dispatch (frame_spine.c).
   - vfx_callback_program_bind (from vfx_renderer_program_bind), the ring and emitter buffer binds (from
     vfx_emitter_c14_write and vfx_emitter_buffer_bind_slots): those are called by vfx_particle_renderer_draw
     (frame_spine.c), the engine's other renderers' draws (f_81297ea0, f_812a0360, f_812a5f20), and gsys' renderers
     (f_802fd370, f_802fd740), whose vtables only engine-built renderers carry.
   - f_812bd080, the custom shader slot lookup: from renderer resource inits (vfx_particle_renderer_res_init,
     f_812964a0, f_8129ea80, f_812a47a0) and gsys' (f_808807d0, f_80881980), all of them for resources the engine builds.
   The engine functions that stay guest code on libs objects are field-only (no indirect calls, no GPU): EmitterSet
   setters, particle setters, f_812abc60 (the calc group loop over System +0x20 / +0x38 / +0x68 / +0x5b8, which ends
   in vfx_calc_job), f_812bcf20 (a destructor of two empty calls). */
#include "hos.h"
#include "patches.h"

PATCH_FUNC(0x81270d60, word(0x39406408), body(0xe3362611496ce1cd), aapcs, none, vfx_guard_draw, as(x30, lr)) {
    hos_fatal_lr(lr, "vfx guard: the engine's vfx_draw ran: libs owns the draw (draw_method_dispatch)");
}
PATCH_FUNC(0x812b9c10, word(0xd503237f), body(0x055adf5bc519d76d), aapcs, none, vfx_guard_draw_list, as(x30, lr)) {
    hos_fatal_lr(lr, "vfx guard: the engine's draw list build f_812b9c10 ran: libs owns the draw list");
}
PATCH_FUNC(0x812ad9e0, word(0xb98cd808), body(0x23e4a512c62a9101), aapcs, none, vfx_guard_program_bind, as(x30, lr)) {
    hos_fatal_lr(lr, "vfx guard: the engine's vfx_callback_program_bind ran: an engine-built renderer draws");
}
PATCH_FUNC(0x812bcd10, word(0xd503237f), body(0x39f4b2bc1360f442), aapcs, none, vfx_guard_ring_uniform, as(x30, lr)) {
    hos_fatal_lr(lr, "vfx guard: the engine's vfx_ring_buffer_bind_uniform ran: an engine-built renderer draws");
}
PATCH_FUNC(0x812bcd60, word(0xd503237f), body(0x01f1669830ea4a47), aapcs, none, vfx_guard_ring_storage, as(x30, lr)) {
    hos_fatal_lr(lr, "vfx guard: the engine's vfx_ring_buffer_bind_storage ran: an engine-built renderer draws");
}
PATCH_FUNC(0x812bcec0, word(0xd503237f), body(0x3fdf6bbaf7546b65), aapcs, none, vfx_guard_emitter_uniform, as(x30, lr)) {
    hos_fatal_lr(lr, "vfx guard: the engine's vfx_emitter_buffer_bind_uniform ran: an engine-built renderer draws");
}
PATCH_FUNC(0x812bd080, word(0xd503237f), body(0xdd585c18860158b1), aapcs, none, vfx_guard_shader_slot, as(x30, lr)) {
    hos_fatal_lr(lr, "vfx guard: the engine's shader slot lookup f_812bd080 ran: an engine-built renderer resource");
}
