// pass_occlusion_depth 0x802ad740 with depth_grid_pass_bind 0x8067e350, and f_80684a40 / f_80684b20 with the default
// vfuncs f_80684990 / f_80684790 / 0x8356b640 (render/occlusion_depth.h). Each rule cites its address.
//
// Deviations fixed against the header's first reading (each checked in the asm):
//  1. the clear values: 8 colours (0, 0, 0, 1.0) then 1.0, 0, not 16 pairs (0, 1.0) (stp xzr, x8 0x802ad9ac..0x802ad9cc);
//  2. the occluder's draw state also sets +4 = 0 (str wzr, [sp, #0x34] 0x802ada08);
//  3. the quad mesh's +0x76c is the primitive, +0x768 the index type (0x802adb50 w1, 0x802adb68 w2);
//  4. the colour path re-reads the size from the depth view ([sp+0x140] 0x802ade6c), sets the target's +0x20 even with
//     a null colour block (0x802ade70), and the clear / callback / free colour flag is the block != null (0x802ad998);
//  5. the callback is the vtable's slot 0, [[x2]] (0x802adbd4..0x802adbe0);
//  6. f_80684a40 writes w[S] bit 5 from x3 bit 0 before the bits 0 / 1 test (0x80684a64..0x80684a7c);
//  7. [S+0x10] holds pointers to the objects (ldr x24, [x23] 0x80684be8; the loop's end sxtw);
//  8. the vfunc +0x38 is never inlined (blr 0x80684f34; default f_80684790 calls +0x30 itself 0x806847c0), the bound
//     program is +0x30 called again after it (0x80684f44) and the default draw takes the program once more
//     (0x80684c90..0x80684cc0); the hooks' arguments are the engine's (V+8, V+0x18, the object for GetAddress);
//  9. the view mask is (1 << (v & 31)) & 0xffff (lsl by register, 0x80684bc8);
// 10. depth_grid_pass_bind binds the third block only when w3 != -1 (0x8067e5dc), the tail call at 0x8067e758; the
//     occluder draw needs the quad mesh's count (none at 0, 0x802adb44) and n < 2 vs instanced as the port's choice.
// The test exception: dta_alloc's desc word +0x34 the engine never writes (0x802ad798 / 0x802ade40 store +0x30 only).
//
// The binds: depth_grid_pass_bind's first two inline ubo_object_bind's body (0x8067e398..0x8067e5d4): the same member
// address, size, slots and stage order as ubo_object_bind; the alignment test compares the getter with the ubo one only
// and calls any other (0x8067e930: ShaderStorageBlock's getter returns +0x88, the port's value), and the first copy
// compares the bind with uniform_block_bind only and calls any other (0x8067f0c0: the storage block's bind is
// BindStorageBuffer, the port's call) - the same calls. f_80684b20's inlined bind (0x80684cd4..0x806859c8) likewise,
// its member index zero-extended (umaddl 0x80684d54) where ubo_object_bind sign-extends (sxtw): equal while
// elements * copy + i < 2^31 (elements <= 0xffff, copy <= 0xf, i < the object count). Its kAllStages stages 0, 1, 2, 6,
// 7 call uniform_block_bind 0x8353e5d0 itself (bl, 0x80685458..): the port's command_bind_uniform_buffer.
#include "port/render/occlusion_depth.h"

#include <cfloat>

#include "port/math/a64_arith.h"
#include "port/render/ubo_object_bind.h"

namespace hr::port::render {

namespace {

constexpr const char* kDepthName = "agl::utl::DepthBufferEx::OcclusionDepthBuffer";   // 0x83d080b1
constexpr const char* kColourName = "agl::utl::DepthBufferEx::OcclusionColorBuffer";  // 0x83def3e0
constexpr uint32_t kDepthFormat = 0x5c, kColourFormat = 0x1a;
constexpr uint16_t kTarget2DArray = 3;          // the view target whose height is not shifted (cmp w8, #3)
constexpr uint32_t kSlotNone = 0xffffffffu;     // depth_grid_pass_bind's w3 == -1: no third bind (0x8067e5dc)

uint32_t location(const uint32_t* words, uint32_t entry) { return words[entry * OcclusionProgram::kEntryWords]; }

/// The view size (0x802ad8c0..0x802ad8ec; the colour path 0x802ade6c..0x802ade94 with 0x802ad904..0x802ad920)
void view_size(const OcclusionTargetFields& f, float& w, float& h) {
    const uint32_t level = f.level & 31u;                          // lsr w8, w8, w10: the register shift
    const uint32_t ws = (uint32_t)f.width >> level;
    const uint32_t hs = (uint32_t)f.height >> level;
    const uint32_t wi = ws > 1 ? ws : 1;                           // cmp w8, #1; csinc hi
    const uint32_t h0 = f.target == kTarget2DArray ? f.height : 1; // cmp w8, #3; csinc eq
    const uint32_t hi = h0 > hs ? h0 : hs;                         // cmp w11, w10; csel hi
    w = (float)wi;                                                 // ucvtf s0
    h = (float)hi;                                                 // ucvtf s1
}

}  // namespace

void depth_grid_pass_bind(const DepthBufferEx& d, const JobHolder& job, const OcclusionProgram& p, uint32_t slot) {
    ubo_object_bind_member(d.view, job, location(p.uniform_locations, 0), 0);    // 0x8067e398..: inline, [P+0x50]
    ubo_object_bind_member(d.work, job, location(p.storage_locations, 0), 0);    // 0x8067e4ac..: inline, [P+0x60]
    if (slot == kSlotNone) return;                                               // cmn w9, #1 (0x8067e5dc)
    const uint32_t entry = p.storage_count > 1 ? 1 : 0;                          // cmp w8, #1; csel hi (0x8067e728)
    ubo_object_bind_member(d.slots[(int32_t)slot], job, location(p.storage_locations, entry), 0);   // smaddl; b ubo_object_bind
}

void pass_occlusion_depth(const OcclusionDepthInput& in, const JobHolder& job, OcclusionDepthHooks& h) {
    const DepthBufferEx& d = *in.dbx;
    // ---- 1. the depth target (0x802ad764..0x802ad88c) ----
    OcclusionTargetDesc desc;
    desc.name = kDepthName;
    desc.format = kDepthFormat;                                    // mov x9, #0x5c; movk #1, lsl #32
    desc.type = 1;
    desc.width = d.grid_x << 3;                                    // lsl w20, w8, #3
    desc.height = d.grid_y << 3;                                   // lsl w24, w9, #3
    desc.depth = 1, desc.mips = 1;                                 // x8 = 0x100000001
    const OcclusionTargetFields f = h.alloc_depth_target(desc);    // dta_alloc 0x802ad7d4, f_80264e70 0x802ad88c
    // ---- 3. the colour target (0x802ad8fc tbnz; 0x802ade1c..0x802ade68) ----
    bool colour = false;                                           // x20: the colour block != null
    OcclusionTarget target;
    if (d.flags_0d & DepthBufferEx::kColourTargetBit) {
        OcclusionTargetDesc c;
        c.name = kColourName;
        c.format = kColourFormat;                                  // mov w8, #0x1a
        c.type = 1;
        c.width = desc.width, c.height = desc.height;              // stp w20, w24, [sp, #0x40]
        c.depth = 1, c.mips = 1;                                   // stp w21, w21
        colour = h.alloc_colour_target(c);                         // x20 = dta_alloc (0x802ade50); f_809ec680
        target.colour = true;                                      // str x22 (the colour view), [sp, #0x100] (0x802ade70)
    }
    // ---- 2. the view size, from the depth view both ways ([sp+0x140] re-read at 0x802ade6c) ----
    view_size(f, target.width, target.height);                     // stp s0, s1, [sp, #0xe8] / [sp, #0xf8]
    // ---- 4. the viewport (0x802ad910..0x802ad980, 0x802addfc..0x802ade18) ----
    OcclusionViewport vp;
    vp.x0 = FLT_MAX, vp.y0 = FLT_MAX;                              // [sp+0xc0] = 0x7f7fffff_7f7fffff
    vp.x1 = -FLT_MAX, vp.y1 = -FLT_MAX;                            // [sp+0xc8] = 0xff7fffff_ff7fffff
    vp.mode = in.viewport_mode;                                    // ldr w8, [x8]; str w8, [sp, #0xd0]
    vp.depth_near = 0.0f, vp.depth_far = 1.0f;                     // stur x9 (0x3f800000_00000000), [sp, #0xd4]
    const uint32_t mode = (uint32_t)vp.mode;
    bool set = false;
    float a = 0, b = 0;                                            // s2 (x1), s0 (the tested extent)
    if (mode == 0 || mode - 3u < 3u) a = target.width, b = target.height, set = true;   // cbnz; sub; cmp #3; b.lo
    else if (mode - 1u <= 1u) a = target.height, b = target.width, set = true;           // sub #1; cmp #1; b.hi
    if (set) {
        vp.x0 = 0.0f;                                              // str wzr, [sp, #0xc0]
        vp.y0 = b > 0.0f ? 0.0f : b;                               // fcmp s0, #0.0; fcsel s3, s1(0), s0, gt
        vp.x1 = a;                                                 // stp s3, s2, [sp, #0xc4]
        vp.y1 = a64::fmaxnm(b, 0.0f);                              // fmaxnm s0, s0, s1
    }
    h.viewport_scissor(vp, target);                                // draw_viewport_scissor 0x802ad990
    // ---- 5. pass_rt_setup (0x802ad994..0x802ad9e0) ----
    OcclusionClearValues clear;
    for (int k = 0; k < 8; k++) clear.values[4 * k + 3] = 1.0f;    // stp xzr, x8 (0x3f800000_00000000) x 8
    clear.values[32] = 1.0f;                                       // str x8 (0x3f800000), [sp, #0xb0]
    h.rt_setup(target, vp, 0x100u + (colour ? 1u : 0u), clear);    // cmp x20, #0; cinc w4, w8 (0x100), ne
    // ---- 6. the occluder draw (0x802ad9e8 tbz; 0x802ad9ec..0x802adbb0) ----
    if (d.flags_10 & DepthBufferEx::kOccluderDrawBit) {
        OcclusionDrawState s;
        s.h00 = 0x101;                                             // strh w8 (0x101), [sp, #0x30]
        s.set_w04 = true, s.w04 = 0;                               // str wzr, [sp, #0x34]
        s.w1c = 0;                                                 // str wzr, [sp, #0x4c]
        h.draw_state(s);                                           // f_802a2bf0 0x802ad9f8, draw_state_blend 0x802ada14
        const OcclusionProgram& p = *in.program_242->base;         // [[[[[g_84caa4a8]+0x10]+0x790]+8]+0x10]
        h.bind_program(p);                                         // shader_program_bind 0x802ada54
        depth_grid_pass_bind(d, job, p, d.slot_14);                // ldrb w3, [x23, #0x14]; bl 0x802ada6c
        h.bind_quad_geometry();                                    // 0x802ada70..0x802adb38
        if (in.quad_index_count != 0) {                            // ldr w25, [x22, #0x790]; cbz (0x802adb44)
            const uint32_t n = d.grid_y * d.grid_x;                // mul w28, w9, w8
            if (n < 2) h.draw_quad();                              // cmp w28, #2; b.hs (0x802adb74)
            else h.draw_quad_instanced(n);                         // 0x802addf4
        }
    }
    // ---- 7. the callback, the end (0x802adbb8..) ----
    h.callback(colour);                                            // strb (x20 != 0), [sp, #0x48]; blr [[x28]]
    h.end(colour);                                                 // 0x802adbe4..0x802add78
}

namespace {

/// The default program (f_80684990 0x80684990; inlined at 0x80684c48..0x80684c6c, 0x80684c9c..0x80684cc0)
const OcclusionProgram* default_program(const OcclusionProgramSet& set) {
    return &set.variations[set.count > 1 ? 1 : 0];                 // cmp w9, #1; csel x9, #0x170, xzr, hi
}

/// vfunc +0x30 of O: the default inlined, else the hook (blr)
const OcclusionProgram* query_program(const OcclusionQueryObject& o, uint32_t i, const OcclusionProgramSet& set,
                                      OcclusionQueryHooks& h) {
    return o.vtable_program == kQueryProgramDefault ? default_program(set) : h.program(i);
}

}  // namespace

bool occlusion_query_draw(OcclusionQuerySet& s, const OcclusionProgramSet& programs, const uint32_t* mesh_counts,
                          const JobHolder& job, uint32_t view, uint32_t a3, OcclusionQueryHooks& h) {
    h.point_size(s.point_size);                                    // SetPointSize(f[S+0xb0]) 0x80684b80
    const uint32_t count = s.count;                                // ldr w8, [x21, #8]
    if (count == 0) return false;                                  // cbz w8 (0x80684b8c): no barrier
    const OcclusionQueryView& v = s.view_blocks[view < s.views ? view : 0];   // cmp w24, w20; csel lo; smaddl 0xa0
    const uint32_t mask = (1u << (view & 31u)) & 0xffffu;          // lsl w8, w19, w24; and #0xffff
    const OcclusionProgram* bound = nullptr;                       // stur xzr, [x29, #-0x28]
    const int64_t n = (int32_t)count;                              // add x8, x23, w8, sxtw #3: the end pointer
    for (int64_t k = 0; k != n; k++) {                             // B2..B37
        const uint32_t i = (uint32_t)k;                            // [x29-4]
        OcclusionQueryObject& o = *s.objects[k];                   // ldr x24, [x23]
        if ((o.view_mask & mask) == 0) continue;                   // ldrh w8, [x24, #0x12]; tst; b.eq
        if (a3 & 1) h.reset_counter();                             // tbz w28, #0; ResetCounter 0x80684c20
        bool special = false;
        if (o.vtable_test != kQueryTestDefault) special = h.test(i, v);   // cmp [g_84cb5938]; blr x9 (O, V+8); tbz w0, #0
        if (special) {
            // 0x80684fd0..0x80685084: the program +0x20 + (count > 2 ? 0x2e0 : 0)
            h.special_bind(programs.variations[programs.count > 2 ? 2 : 0]);   // cmp w9, #2; csel hi
            bound = nullptr;                                       // stur xzr, [x29, #-0x28]
        } else {
            const OcclusionProgram* p = query_program(o, i, programs, h);   // 0x80684c3c..0x80684c6c / B46
            if (bound != p) {                                      // cmp x9, x0; b.ne B39 (0x80684c78)
                if (o.vtable_bind == kQueryBindDefault) {          // blr [vt+0x38] (O, holder, V+0x18) 0x80684f34
                    // f_80684790 0x80684790
                    const OcclusionProgram* q = query_program(o, i, programs, h);   // blr [vt+0x30] 0x806847c0
                    h.bind_program(*q);                            // shader_program_bind 0x806847cc
                    ubo_object_bind_member(v.block, job, location(q->uniform_locations, 0), 0);   // ubo_object_bind_uniform 0x806847ec
                    h.bind_query_geometry();                       // 0x806847f0..0x806848c4
                } else {
                    h.bind_view(i, v);
                }
                bound = query_program(o, i, programs, h);          // blr [vt+0x30] 0x80684f44 (never inlined)
            }
            if (o.vtable_draw == kQueryDrawDefault) {              // cmp [g_84cb5948] (0x80684c88)
                const OcclusionProgram* q = query_program(o, i, programs, h);   // 0x80684c90..0x80684cc0 / B49
                const uint32_t entry = q->uniform_count > 3 ? 3 : 0;   // cmp w8, #3; csel x26, #0x30, xzr, hi
                ubo_object_bind_member(s.objects_block, job, location(q->uniform_locations, entry), (int32_t)i);   // 0x80684cd4..
                const uint32_t kind = o.kind < 3 ? o.kind : 0;     // cmp x9, #3; csel lo (0x80684e0c)
                if (mesh_counts[kind] != 0) h.draw_mesh(kind);     // ldr w25, [x19, #0x30]; cbz; DrawElements 0x80684e74
            } else {
                h.draw(i);                                         // blr x9 (O, holder, S+0x18, i) 0x806850b0
            }
        }
        if (a3 & 1) {                                              // tbz w28, #0 (0x80684e88)
            uint32_t m = (uint32_t)o.report_c * (uint32_t)o.report_f;   // mul w8, w9, w8
            if (m >= o.marks) m = 0;                               // cmp w8, w9; b.hs (unsigned)
            o.mark_bytes[m] |= 1;                                  // ldrb / orr #1 / strb [x9, w8, uxtw]
            const uint64_t slot = (uint64_t)o.report_f * (uint64_t)o.report_c;   // umull x8, w8, w9
            h.report_counter(i, o.report_address + (slot << 5));      // add x2, x0, x8, lsl #5; ReportCounter 0x80684efc
        }
    }
    h.barrier(8);                                                  // Barrier(cmd, 8) 0x80684f68
    return true;                                                   // cmp w8 ([sp+0x20] = count), #0; cset ne
}

void occlusion_queries(const OcclusionQueryInput& in, const JobHolder& job, OcclusionQueryHooks& h) {
    OcclusionQuerySet* s = in.set;                                 // ldr x8, [x0, #0x48]
    if (!s) return;                                                // cbz x8 (0x80684a44)
    s->flags = (s->flags & ~0x20u) | (in.colour_target ? 0x20u : 0u);   // tst w3, #1; csel; and; orr; str
    if ((s->flags & 3u) != 3u) {                                   // bics wzr, w9 (3), w8; b.ne (0x80684a90)
        *in.q_flags_70 |= 2;                                       // 0x80684b14, 0x80684af4
        return;
    }
    OcclusionDrawState st;
    st.h00 = 1;                                                    // strh w9 (1), [sp, #0xc]
    st.set_w04 = true, st.w04 = 0;                                 // str wzr, [sp, #0x10]
    st.w1c = (s->flags & 0x20u) ? 0xfu : 0u;                       // sbfx w8, w8, #5, #1; and #0xf; str [sp, #0x28]
    st.set_b6e = true, st.b6e = 1;                                 // strb w9, [sp, #0x7a]
    h.draw_state(st);                                              // f_802a2bf0 0x80684aa0, draw_state_blend 0x80684acc
    const bool any = occlusion_query_draw(*s, *in.program_134, in.unit_mesh_counts, job, in.view, 1, h);   // 0x80684ae0
    *in.q_flags_70 |= (uint8_t)((any ? 4 : 0) | 2);                // tst w0, #1; orr #4; csel; orr #2
}

}  // namespace hr::port::render
