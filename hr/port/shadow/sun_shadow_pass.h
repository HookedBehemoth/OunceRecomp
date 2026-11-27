// Verified against 0x806687e0..0x80669450 by line on 2026-11-27: 0 deviations fixed
// The sun shadow pass and its cascade job calls. Spans: sun_shadow_delegate_invoke 0x806687e0..0x80668810
// (f_806687e0), sun_shadow_cascade_job_call 0x80668820..0x80668898 (f_80668820), pass_job_caller 0x806688c0..
// 0x80668fb8, pass_sun_shadow 0x80668fc0..0x80669450, each whole.
//
// Translation unit: 0x806687e0..0x80669460 (adjacent; pass_sun_shadow_alloc 0x80669460 follows). Likely original
// unit (I): the shadow module's pass class (the module A's per-view pass calls; pass_job_caller is shared by 32 bl
// callers, the other passes of the pipeline).
//
// The path from the pass to the draws: pass_sun_shadow (per view) picks the view's sun shadow F, marks the core's
// pass slot with the view, allocates the cascade targets once, and calls the cascade caller
// (shadow/sun_shadow_cascades.h). Per cascade k that sets the target (pass_sun_shadow_cascade, hook) and calls F's
// delegate: sun_shadow_delegate_invoke -> sun_shadow_cascade_job_call, which, when the module enables cascade k,
// calls pass_job_caller(the slot's view, holder, k + 1). pass_job_caller takes the pass entry k + 1 (its key:
// shadow/cascade_pass_key.h), finds the queue's job record by the key's crc32 and bytes, sorts its jobs by order and
// calls their recorded command lists (the render jobs: render_job_record mask 0, render/record_loop_plain.h); without
// a record it draws the pass inline (pass_draw_inline, hook). After the cascades, the depth map is bound into the
// view's texture table (slot 0 or 1..3). With the other shadow entries on, each entry's shadows are drawn first, the
// same way, at a size from the view's rect.
#pragma once

#include <cstdint>

#include "port/render/record_loop_plain.h"
#include "port/shadow/types.h"

namespace hr::port::shadow {

/// The cascade caller's argument (pass_sun_shadow_cascade_caller's sp+8)
struct CascadeArg {
    int32_t cascade = 0;                 // +0x00: k
    SunShadowPass* shadow = nullptr;     // +0x08: F
    PassHolder* holder = nullptr;        // +0x10
};

/// The inputs the pass calls compare with or pass on (guest addresses and image words)
struct PassCallConstants {
    render::ObserverDefaults observer;   // the observer slots' defaults (g_84cb5d98 here)
    uint64_t key_vtable = 0;             // [g_84ca9cf0]: + 0x10 stored at the call key's +0x88
    uint32_t tls_slot = 0;               // w[0x84e9f7ac] (= [[g_84ca78d0]]: the GOT word at 0x84ca78d0 is 0x84e9f7ac in the image, C): the core index slot (value - 1)
    int32_t entry_kind = 0;              // sh[[g_84ea2678]]: the other shadow entries' kind bound into the view
    CascadeEndConstants cascade_end;     // the cascade caller's (shadow/sun_shadow_cascades.h)
};

// ---- hooks ----------------------------------------------------------------------------------------------------

/// os_get_tls_value (slot): 0, or the core index + 1
uint64_t os_get_tls_value(uint32_t slot);
/// nn::os::GetCurrentCoreNumber
int32_t os_get_current_core_number();
/// The delegate's function on its adjusted object: (object, arg) (sun_shadow_cascade_job_call for the sun shadow)
void call_delegate_function(uint64_t function, const void* object, CascadeArg* arg);
/// [[holder+0xd8]+0x10] = 1, then nvnCommandBufferCallCommands(cmd, count, handles) ([g_84cadab0]), or its inline
/// copy 0x80668dec..0x80668f70 when w[[g_84ca2dd8]] != 0
void command_call_commands(uint64_t cmd, int32_t count, const uint64_t* handles);
/// pass_draw_inline 0x80681320 (queue, holder, key, view, &range, 0, out, view+0x5e8): the pass without job records
void pass_draw_inline(const PassQueue* queue, PassHolder* holder, PassCallKey* key, ViewElement* view,
                      const uint64_t* range, uint32_t zero, uint32_t* out, uint64_t unk_5e8);
/// system_texture_table_write 0x80667d20 (view, 2)
void system_texture_table_write(ViewElement* view, uint32_t mode);
/// pass_sun_shadow_alloc 0x80669460 (F+0x398, holder, cascades, F+0x270)
void pass_sun_shadow_alloc(ShadowTarget* target, PassHolder* holder, int32_t cascades, uint32_t unk_270);
/// [[O]+0xd8](O): the other shadow entry object's kind
int32_t call_shadow_entry_kind(uint64_t function, ShadowEntryObject* object);

// ---- the functions --------------------------------------------------------------------------------------------

/// sun_shadow_delegate_invoke 0x806687e0 (D, arg): the delegate's member function call
void sun_shadow_delegate_invoke(const CascadeDelegate& delegate, CascadeArg* arg);

/// sun_shadow_cascade_job_call 0x80668820 (A, arg): cascade arg->cascade's jobs, when the module enables it
void sun_shadow_cascade_job_call(const ShadowModule& a, const CascadeArg& arg, const PassCallConstants& constants);

/// pass_job_caller 0x806688c0 (V, holder, i): calls pass i's jobs; returns the pass entry's on bit
uint32_t pass_job_caller(ViewElement& view, PassHolder& holder, int32_t index, const PassCallConstants& constants);

/// pass_sun_shadow 0x80668fc0 (A, holder, V)
void pass_sun_shadow(ShadowModule& a, PassHolder& holder, ViewElement& view, const PassCallConstants& constants);

}  // namespace hr::port::shadow
