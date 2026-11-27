// f_835688b0 (sun_shadow_cascades_finish; 1019 instructions, 0x835688b0..0x8356989c, whole) as a pass port
// Verified against 0x835688b0..0x8356989c by line on 2026-11-27: 0 deviations fixed (the hook order and arguments,
// the three passes per layer, the variation choice and its csel lo fallback, the uniform slots and values, both target
// descriptions, the viewport and framebuffer words, the dirty / layer / slice updates; the stage keys and the
// RegisterUBO offsets are the archive's, not the code's).
// Test: hr/port/tests/sun_shadow_vsm_pass/ (emu.py runs the engine under unicorn with every callee logged, host.cpp
// replays the log through the hooks below).
//
// Caller: pass_sun_shadow_cascade_caller 0x8028f770 (x0 = F+0x398, the target object T; x1 the pass holder), after the
// cascades when F+0x3e8 == 1 (shadow/sun_shadow_cascades.h declares it as the hook sun_shadow_cascades_finish; an
// adapter maps it here). It turns the cascades' depth array into a variance shadow map: per layer three fullscreen
// passes of agl_technique_shdw's program "vsm" (moments, horizontal blur into a temporary, vertical blur back), and
// then points T+0x1d8 (the shadow's sampled texture word) at the vsm target's view.
//
// The program: [[[[g_84caa4a8]]+0x10]+0x3e8] = the ShaderHolder's program 125 (heap_graphics_rest 0x80b72340: the
// table 0x84c23b50 of {archive, name}, entry 125 = {5 agl_technique_shdw, "vsm"}; [[g_84caa4a8]] = [0x84ea1dc0], the
// holder; +0x10 its program pointers, pushed in table order, a null for a name not found). P = [prog+8], the
// program's variation set: P+0x10 variation 0, P+0x18 the count of the others, P+0x20 the others (0x170 bytes each)
// (I: consistent with the archive's six variations and with the selection below; heap_graphics_rest names the
// uniforms on prog and on every entry of P+0x20). The archive's variations (options PASS(3) x SAMPLER_2D_ARRAY(2), the
// last fastest; tools/dump/sharcb.py on agl_technique_shdw.sharcb), with the stage keys (VS / FS):
//   v0 PASS 0, 2D        3234df86ca5d0099 / beb18058cda80ca5    moments from the depth (2D)
//   v1 PASS 0, 2D array  3234df86ca5d0099 / de3ba2d0850a0e01    moments from the depth array's layer cSlice
//   v2 PASS 1, 2D        ac490260aed542f7 / 9870d0f1268fb52c    blur (2D source)
//   v3 PASS 1, 2D array  ac490260aed542f7 / c2946d84b2b2e691    blur (array source, layer cSlice)
//   v4 PASS 2, 2D        ac490260aed542f7 / 9870d0f1268fb52c
//   v5 PASS 2, 2D array  ac490260aed542f7 / 9870d0f1268fb52c    (its source is the 2D temporary either way)
// With the depth array's type h[+0x4a] == 4 (2D array): passes v1, v3, v5 (P+0x20 entry 0 / 2 / 4); else v0, v2, v4
// (P+0x10, P+0x20 entry 1 / 3). An entry index at or past [P+0x18] takes entry 0 (csel lo).
// The uniforms (heap_graphics_rest's case 125, 0x80b7b1b8..: slot 0 "cInvTexSize", slot 1 "cSlice", sampler 0
// "cTexture"); in the archive both live in "RegisterUBO": cInvTexSize at +0x00 (vec4), cSlice at +0x10 (float).
// Per pass, slot 0 (written in passes 2 and 3) and slot (w[prog+0x38] > 1 ? 1 : 0) (cSlice, every pass); a slot whose
// word [[prog+0x40] + 0x10 s] is -1 is not written:
//   pass 1: cSlice = k                                  texture: the depth array (view bytes 0 0 0) -> vsm layer k
//   pass 2: cInvTexSize = {1/w, 0, h/w, 1}, cSlice = k   texture: vsm (view bytes 1 1 0)            -> the temporary
//   pass 3: cInvTexSize = {0, 1/h, h/w, 1}, cSlice = k   texture: the temporary (1 1 0)             -> vsm layer k
// with w, h = T+0x70 / T+0x90 (scvtf), k = the layer (ucvtf).
// The targets: "vsm" (f_8353fd20 (T+0x2e0, holder, b[T+0x110], desc)): agl format 0x27 (NVN 0x16 RG32F through the
// table 0x83f4848c), the depth array's type, w x h, layers max(f_806546a0(depth array), h[depth array +0x44]) (signed),
// 1 level. "vsm_temp" (dta_alloc (g_84ea1b80's object, holder, desc, 1 & ~b[T+0x110])): format 0x27 (RG32F), type 1
// (2D), w x h, 1 layer, 1 level; freed after the layers (dta_free ([g_84ca9c68], temp); not null-checked there).
// The viewport (sp+0x38): {min x, min y, max x, max y} = {w <= 0 ? w : 0 (the int compare), h > 0 ? 0 : h,
// w <= 0 ? 0 : w, fmaxnm(h, 0)} for the mode word [[g_84cb4c38]] 0 or 3..5; mode 1 / 2 swaps the axes (x from h:
// scvtf(min(h, 0)), ucvtf(max(h, 0)); y from w); any other mode keeps {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX}. Then
// the mode word, 0, 1.0. The framebuffer object (x29-0x90) holds {w, h, scvtf(min(w, 0)), scvtf(min(h, 0)),
// ucvtf(max(w, 0)), ucvtf(max(h, 0))} at +8..+0x1c and the color target at +0x20 (the target view), depth +0x60 null.
//
// Behind the hooks (engine detail, not ported): the framebuffer object's and the views' construction and destruction
// (vtables g_84c1ff88, g_84ca9c78, g_84ca9c80, g_84ba9ee0 / g_84ba9eb0; f_80ec8de0, libc_memset, f_8093c520 /
// f_8093c5d0 / f_80654690), the views' copies of the texture objects (0x38 bytes, libc_memcpy 0x28, f_8093c780 /
// f_8093d1f0, +0xb8 / +0xba), the draw state's default and edits (f_802a2bf0, then +0 h = 0, w[+4] bit 0 cleared,
// w[+0x1c] low nibble 3, draw_state_blend), the program's +0x14 sync (ldseta / f_80654d70 / the sleep loop / swp),
// the fullscreen draw ([g_84ea1b98] +0x4d8 count (none when 0), +0x4b4 primitive, +0x4b0 index type, +0x4e0 buffer;
// [holder+0xd8]+0x10 = 1; DrawElements, or its inline command 0xa0050e04 when [g_84ca2dd8] != 0).
#pragma once

#include <cstdint>

#include "port/shadow/types.h"

namespace hr::port::shadow {

/// A target description (dta_alloc's / f_8353fd20's x2 / x3 at sp+0x2d8, 0x38 bytes; as normalmap_draw.h's)
struct VsmTargetDesc {
    const char* name = nullptr;       // +0x00: "vsm" (0x83d14788) / "vsm_temp" (0x83cbd4d4)
    uint32_t format = 0x27;           // +0x08: agl format 0x27 (NVN RG32F)
    uint32_t type = 1;                // +0x0c: the texture type
    int32_t width = 0, height = 0;    // +0x10, +0x14: T+0x70, T+0x90
    int32_t depth = 1;                // +0x18: layers
    uint32_t mips = 1;                // +0x1c
    uint64_t ptr = 0;                 // +0x20
    uint32_t unk_28 = 0, unk_2c = 0;  // +0x28, +0x2c
    uint32_t flags = 0;               // +0x30
};

/// A uniform slot of a program ([prog+0x40] + 0x10 s)
struct VsmUniformSlot {
    int32_t location = -1;            // +0x00: -1: not bound
    uint32_t unk[3] = {};
};

/// A program (0x170 bytes in the engine): the fields read
struct VsmProgram {
    uint32_t sync = 0;                // +0x14: nonzero: the program's lazy setup runs first (load-acquire; the setup
                                      // swaps it to 0: sync_program clears it)
    uint32_t uniform_count = 0;       // +0x38
    const VsmUniformSlot* slots = nullptr;   // +0x40
};

/// The program's variation set P = [prog+8]
struct VsmProgramSet {
    VsmProgram* base = nullptr;             // +0x10: variation 0
    uint32_t count = 0;                     // +0x18: entries of +0x20
    VsmProgram* variations = nullptr;       // +0x20: variations 1.. (0x170 each)
};

/// The viewport block (sp+0x38; draw_viewport_scissor's x0, f_809ebaf0's x2)
struct VsmViewport {
    float rect[4] = {};               // +0x08: min x, min y, max x, max y
    uint32_t mode = 0;                // +0x18: [[g_84cb4c38]]
    float min_depth = 0.0f;           // +0x1c
    float max_depth = 1.0f;           // +0x20
};

/// The framebuffer object's size words (x29-0x90 +8..+0x1c)
struct VsmFramebuffer {
    float width = 0, height = 0;      // +0x08
    float min_x = 0, min_y = 0;       // +0x10
    float max_x = 0, max_y = 0;       // +0x18
};

/// The render target view (sp+0x2d8, kept across the passes and layers)
struct VsmTargetView {
    const void* texture = nullptr;    // the texture object copied in (its +0x00..+0xc2)
    uint32_t dirty = 0xff;            // +0xd8: |= 4 on each copy, 2 on a layer change, 1 on a slice change
    uint16_t layer = 0;               // +0xdc
    uint8_t slice = 0;                // +0xde
};

/// The pass's hooks, in the engine's terms
struct VsmPassHooks {
    virtual ~VsmPassHooks() = default;
    virtual int32_t layer_count(const ShadowDepthArray* depth) = 0;               // f_806546a0 (depth array)
    virtual void ensure_target(ShadowTarget& t, uint8_t keep, const VsmTargetDesc& d) = 0;   // f_8353fd20 (T+0x2e0,
                                                                                  // holder, keep, d): sets t.vsm_target
    virtual void make_view(ShadowTarget& t) = 0;                                  // f_809e8270 (T+0x2e8, [T+0x2e0])
    virtual void* alloc_temp(const VsmTargetDesc& d, uint32_t w3) = 0;           // dta_alloc (g_84ea1b80's, holder, d, w3)
    virtual void set_draw_state() = 0;                                            // f_802a2bf0, edits, draw_state_blend
    virtual void set_viewport(const VsmViewport& vp, const VsmFramebuffer& fb) = 0;   // draw_viewport_scissor
    virtual void bind_quad_geometry() = 0;                                        // f_809f1180, f_809f0a20 ([[g_84ca9c38]]
                                                                                  // + 0x12c8, holder)
    virtual void bind_program(VsmProgram& p) = 0;                           // shader_program_bind
    virtual void sync_program(VsmProgram& p) = 0;                                 // [p+0x14] != 0; clears it
    virtual void set_uniform(VsmProgram& p, uint32_t slot, uint32_t count, const float* v) = 0;   // f_809f0b30
    virtual void commit_program(VsmProgram& p) = 0;                         // f_809f1170
    virtual void bind_texture(VsmProgram& p, const void* source, const uint8_t view[3]) = 0;
                                                                                  // shader_program_texture_bind (p,
                                                                                  // holder, 0, the view: +0xdc..+0xde)
    virtual void set_target(VsmTargetView& view, const VsmViewport& vp, const VsmFramebuffer& fb) = 0;
                                                                                  // the view's vfunc +0x10, then
                                                                                  // f_809ebaf0 (fb, holder, vp, 1)
    virtual void draw_fullscreen() = 0;                                           // the quad's DrawElements
    virtual void end_target() = 0;                                                // f_802801f0 (fb, holder)
    virtual void texture_barrier(const void* texture, uint64_t bits) = 0;        // f_809ebc00 (texture, holder, &{2})
    virtual void free_temp(void* temp) = 0;                                       // dta_free ([g_84ca9c68], temp)
    virtual void finish(ShadowTarget& t) = 0;                                     // f_83567f70 (T)
};

/// The inputs the function reads outside T
struct VsmPassInput {
    VsmProgramSet* programs = nullptr;         // [[[[[g_84caa4a8]]+0x10]+0x3e8]+8] (re-read per pass)
    uint32_t viewport_mode = 0;                // [[g_84cb4c38]]
};

/// f_835688b0 (T, holder)
void sun_shadow_vsm_pass(ShadowTarget& t, const VsmPassInput& in, VsmPassHooks& h);

}  // namespace hr::port::shadow
