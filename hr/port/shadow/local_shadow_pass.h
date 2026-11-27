// Verified against 0x80256494..0x80256958, 0x80256c54..0x80256e34, 0x802573f0..0x80257a6c, B311/B312, B791..B794,
// B597/B730, B684..B688 by line on 2026-11-27: 5 deviations fixed
// The local depth shadows' light loop of pass_local_shadow (0x80255be0, backtrace 0x802582c4): per light, the
// casters' depth draw into the light's map, then the resolve draw onto the shadow mask before the merge. Spans:
// local_shadow_light 0x802564b0..0x80256958 with the resolve 0x8025695c..0x802583c0 and the flag set at 0x80256494;
// inside it local_shadow_casters_call 0x80256500..0x80256898 (B41..B77, B311..B312, B791..B794),
// local_shadow_resolve_state 0x80256c54..0x80256d6c, local_shadow_resolve_program 0x80256d70..0x80256e34 (B696..B702)
// and local_shadow_block_fill 0x8025740c..0x80257a6c. The pass's entry (0x80255be0..0x802564a4: the M+0xc0c bit 17
// return, the mutex, the list setup) and its end (B467: the vfx draw, f_831e5990, the barrier, the descriptor
// releases) are not ported.
//
// The draw sequence per light with L+0x5f8 bit 2:
// 1. The map: pass_local_shadow_depth(L+0x100, holder, 1) sets the light's map target; the casters are the light's
//    pass list entry's queue, called by the depthshadow pass key (pass 8, view slot = the light's slot in its list,
//    "LocalDepthShadow::drawDepth"): the recorded job lists in order, or pass_draw_inline; then the target pop.
// 2. The resolve (M+0xc0c bit 2): a barrier, the mask target, the blend state (colour write mask G|B by the light's
//    outputs, blend MIN), the program variation, the depth map and linear depth textures, the 0x200-byte block, and
//    one indexed draw of the unit cube; then the mask target pop.
#pragma once

#include <cstdint>

#include "port/shadow/local_shadow_types.h"
#include "port/shadow/sun_shadow_pass.h"

namespace hr::port::shadow {

/// The guest values the pass compares with or passes on
struct LocalShadowPassConstants {
    render::ObserverDefaults observer;   // g_84cb5d98: the observer's no-observer slot
    uint64_t key_vtable = 0;             // [g_84ca9cf0]: + 0x10 at the key's +0x88 ([sp+0x30])
    uint64_t key_mask_object = 0;        // &g_84baa450: the key's +0x50
    uint64_t key_bias_function = 0;      // &draw_bias_per_shape (0x831e5d50): the key's +0x60
    uint64_t key_name = 0;               // "LocalDepthShadow::drawDepth" (0x83d39695): the key's +0x70
    uint64_t manager_address = 0;        // M's guest address (x24): the key's +0x58
    uint32_t rotation_mode = 0;          // w[[g_84cb4c38]]: the key's +0xa0
    const int32_t* lights_per_list = nullptr;   // g_83ca34e0 (file data: 0xfa, 0x10, 0x5460, 0x11940, …), by M+0xc60
};

/// The main camera's values the block reads (the recorder call's a2 / a4 / a5)
struct LocalShadowMainCamera {
    float inv_view[3][4] = {};       // [a2+0x18]+0x30..+0x5f: the camera's world matrix
    float view[3][4] = {};           // a4+0x08..+0x37: the camera's view matrix
    float near_z = 0;                // a5+0x98 (getNear; the inline slot when [[a5]+0x20] == g_84cb4c58)
    float far_z = 0;                 // a5+0x9c (getFar, g_84cb4c60)
    float fovy = 0;                  // a5+0xa0 (g_84cb4c68)
    float aspect = 0;                // a5+0xb0 (g_84cb4c70)
};

/// The mask target's size words the block reads (sp+0x1d8 / +0x1da / +0x1e2)
struct ResolveTargetSize {
    uint16_t width = 0;              // sp+0x1d8
    uint16_t height = 0;             // sp+0x1da
    uint16_t kind = 0;               // sp+0x1e2: 3: the height is taken unclamped (a 0 height divides by 0)
};

/// The resolve's blend / depth state (sp+0x5e8, 0x74 bytes) handed to draw_state_blend. Only write_mask is named
/// (U for the other bytes' meanings; the capture shows cull front, depth test function 6, no depth write, blend MIN).
/// Byte +0x6f is the one byte the code does not write (the engine's stack; here whatever the caller left).
struct ResolveBlendState {
    uint8_t bytes[0x74] = {};        // the engine's layout
    static constexpr int kWriteMask = 0x1c;   // +0x1c: 0xfffffff0 | 2 (G, with shadow_alpha > 0) | 4 (B, with ao_type)
};

/// The block words (0x200 bytes, the ring copy); the words the fill does not write are left as they were
struct LocalShadowBlock {
    float words[0x80] = {};
};

// ---- hooks ----------------------------------------------------------------------------------------------------

/// pass_local_shadow_depth 0x802640a0 (L+0x100, holder, 1): the light's map target and its clear
void pass_local_shadow_depth(LocalShadowLight& light, PassHolder& holder, int32_t mode);
/// 0x8025689c..0x802568f0, B518 / B519 / B690: the map target's pop ([[L+0x2b0]+0x28], or the holder's target stack
/// inline: depth − 1, the previous target bound again)
void local_shadow_target_pop(LocalShadowLight& light, PassHolder& holder);
/// 0x80256908..0x80256940 (B376 when L+0x5d4 is busy, U): nvnDeviceGetTextureHandle(device, L+0x550, L+0x5da) into
/// [L+0x5e0]
void local_shadow_publish_texture_handle(LocalShadowLight& light);
/// 0x8025695c..0x80256c50: the barrier (0x12, or 0x112 by [[g_84ca2d60]]+0x9cc bit 1), the viewport and scissor
/// by the rotation mode, the depth range (0, 1), the mask target push and draw_set_render_targets; fills the size
void local_shadow_resolve_target_begin(PassHolder& holder, ResolveTargetSize& size);
/// draw_state_blend (sp+0x5e8, holder, s0 = L+0x858) at 0x80256d6c
void draw_state_blend(const ResolveBlendState& state, PassHolder& holder, float ao_scale);
/// 0x80256e38..0x80257020: the program bind (g_84cad9c8 with the program's +0xc0, mode 0x20 / 0xff by holder+0x183)
void local_shadow_bind_program(const void* program, PassHolder& holder);
/// 0x80257020..0x802573f0: the depth map with its compare sampler (L+0x4e8.., +0x550) and the linear depth
/// ([g_84ca2d50]+0x18) bound through the program's reflection slots
void local_shadow_bind_textures(const void* program, LocalShadowLight& light, PassHolder& holder);
/// math_tanf (0x8575c7f0)
float math_tanf(float x);
/// sead_persp_proj_inline_a 0x8025b910 (a5): the main camera's projection matrix (updated when dirty; pure)
const float (*main_projection_matrix())[4];
/// 0x802578bc..0x802579bc: the block's 0x200 bytes in the ring at *g_84cb4fc8 (+0x6c offset, 0x100 aligned, wraps
/// at +0x38), with its descriptor index (+0x68 mod +0x48); null when the ring has no buffer (B540, U)
LocalShadowBlock* local_shadow_block_alloc();
/// 0x80257a70..0x802583bc: the block bound through the program's slot words, the camera block (a2[0x598]), the
/// environment block, the vertex attribute / stream state ([g_84ca9c38]+0x304 / +0x348), the vertex buffers
/// (+0x2f0 / +0x2f8) and the indexed draw ([g_84ca9c30]+0x790 indices, +0x768 / +0x76c, buffer +0x798)
void local_shadow_resolve_draw(const void* program, LocalShadowBlock* block, PassHolder& holder);
/// 0x802583c0..: the mask target's pop
void local_shadow_resolve_target_end(PassHolder& holder);

// ---- the port -------------------------------------------------------------------------------------------------

/// local_shadow_casters_call (0x80256500..0x80256898): the light's pass list entry (light index / the lights per
/// list, clamped to entry 0), the bias pair into the view (+0x4d4 its first word, +0x4d0 its second), the map
/// target, the pass key (slot = the light's index within its list), the gates (the queue's records, its present
/// mask, the view's kNoJobs), the record by crc32 and bytes; found: the jobs sorted by order, the recorded command
/// lists called; not found: pass_draw_inline between the observer's begin and end events (out null).
void local_shadow_casters_call(LocalShadowManager& m, LocalShadowLight& light, int32_t light_index,
                               const float* bias, PassHolder& holder, const LocalShadowPassConstants& constants);

/// local_shadow_resolve_state (0x80256c54..0x80256d6c): false when the light writes neither output (ao_type 0 and
/// shadow_alpha ≤ 0; a NaN alpha draws); else the blend state with the write mask by the outputs.
bool local_shadow_resolve_state(const LocalShadowLight& light, ResolveBlendState& state);

/// local_shadow_resolve_program (0x80256d70..0x80256e34): the variation index, the sum of each option's value times
/// its stride (an option past the count takes option 0's stride): PCF_TYPE, GLASS_TRUTH_DISCARD,
/// ENABLE_ROTATE_JITTERING, ENABLE_OUTPUT_SHADOW, OUTPUT_AO_TYPE, ENABLE_PIXEL_DIST_FADEOUT. Returns the program:
/// variation 0 (index ≤ 0) [obj+0x10], else [obj+0x20] + (index − 1) × 0x170 (past the count: variation 1).
const void* local_shadow_resolve_program(const LocalShadowManager& m, const LocalShadowLight& light);

/// local_shadow_block_fill (0x8025740c..0x80257a6c): the resolve block. The main camera's world matrix, its
/// near / far − near, tan · aspect, −tan, (tan · aspect) · 0, tan · −0, the box's clip matrix P × R with
/// R = V × [box; (0, 0, 0, 1)], R's inverse (the code's cofactor expansion; on a zero determinant the rows are
/// (partial, 0, 0, 0)), the light's shadow matrix, the light's damp, PCF, alpha and fade words, D in view space, and
/// 1 / the target size. +0x48..+0x4f, +0x15c, +0x16c and +0x178.. are not written.
void local_shadow_block_fill(LocalShadowBlock& block, const LocalShadowLight& light, const LocalShadowMainCamera& cam,
                             const float (*proj)[4], float tan_half_fovy, const ResolveTargetSize& size);

/// local_shadow_light (0x802564b0..0x802564c0, 0x802564d0..0x802564fc, 0x8025689c..0x80256958, 0x80256494): one
/// light list entry. Lights without L+0x5f8 bit 2 are skipped. Otherwise the draw mark is cleared, the casters are
/// called (unless M mode 2, light type 8, bit 21 and not L+0x5f0 bit 1), the map target popped, L+0x5f0 bit 1
/// cleared and the texture handle published; with M+0xc0c bit 2 the resolve follows; then L+0x5f8 bit 3 is set.
void local_shadow_light(LocalShadowManager& m, const LightListEntry& entry, PassHolder& holder,
                        const LocalShadowMainCamera& cam, const LocalShadowPassConstants& constants);

}  // namespace hr::port::shadow
