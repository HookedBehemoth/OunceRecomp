// f_80291fc0 0x80291fc0 with f_80292ef0, f_8043f6a0 and f_8043f950 (render/camera_alpha.h). Each rule cites its address.
//
// The binds: f_8043f950's kind 3 inlines ubo_object_bind's body (0x8043fa7c..0x80440ea8: the member size by the vtable's
// alignment slot compared with [g_84cb56e0] then [g_84cb4fa8], else called; the location word re-joined from its bytes
// and compared with -1; the address umaddl count * (copies >> 4) * member + base; the stage blocks of modes 0xff, 0xfe,
// 0xfb, 0xfd, 0xfc in ubo_object_bind's order, each bind compared with [g_84cb56e8] (BindUniformBuffer) then [g_84cb4fb8]
// (BindStorageBuffer), else virtual): ubo_object_bind_member's calls. ubo_object_bind_uniform 0x8029f590 (the view
// blocks) compares the alignment getter with the ubo one only and the bind with uniform_block_bind only, calling any
// other (ShaderStorageBlock's getter returns +0x88, its bind is BindStorageBuffer): the same calls as
// ubo_object_bind_member at the word [[P+0x50]] (entry 0).
#include "port/render/camera_alpha.h"

#include <cfloat>

#include "port/math/a64_arith.h"
#include "port/render/ubo_object_bind.h"

namespace hr::port::render {

namespace {

constexpr const char* kColourName = "Color";   // 0x83d1c412
constexpr const char* kDepthName = "Depth";    // 0x83cfb3fa
constexpr const char* kTargetName = "";        // [g_84c9dad0] = 0x83f04f8c (0x802927f0)
constexpr uint32_t kColourFormat = 0x1e, kDepthFormat = 0x5c;
constexpr uint16_t kTarget2DArray = 3;
constexpr uint32_t kBarrier = 0x12, kBarrierExtra = 0x100;

uint32_t location(const uint32_t* words, uint32_t entry) { return words[entry * OcclusionProgram::kEntryWords]; }

const CameraAlphaView& view_element(const CameraAlphaRenderer& x, uint32_t view) {
    const uint32_t v = view < x.views ? view : 0;                  // cmp w2, w8; csel w, w2, wzr, lo
    return x.view_blocks[(int32_t)v];                              // smaddl x, w, #0xa0, [X+0x38]
}

/// The item's uniform entry (0x80292fc8..0x80292fe0 / 0x8043f7b0..0x8043f7c8)
uint32_t item_location(const OcclusionProgram& p) {
    return location(p.uniform_locations, p.uniform_count > 1 ? 1 : 0);   // cmp w8, #1; csel x8, #0x10, xzr, hi
}

void draw_mesh(uint32_t offset, const CameraAlphaMesh& m, CameraAlphaHooks& h) {
    if (m.count == 0) return;                                      // cbz (0x8043fbf4, 0x8043fd68; f_809f0900 0x809f091c)
    h.draw_mesh(offset, m);
}

}  // namespace

void camera_alpha_item_draw(const CameraAlphaItem& item, const CameraAlphaShapes& s, const JobHolder& job,
                            uint32_t loc, uint32_t a3, CameraAlphaHooks& h) {
    namespace G = CameraAlphaGeometry;
    uint32_t tri_offset, line_offset;
    const CameraAlphaMesh* tri;
    const CameraAlphaMesh* lines;
    switch (item.shape) {                                          // ldr w8, [x0, #0xc]
    case (uint32_t)CameraAlphaShape::kBox:                         // cmp w8, #3; b.ne (0x8043f99c)
        h.bind_vertex_array(G::kArrayBox);                         // +0x304 / +0x348, buffers +0x2f0 (0x8043f9a4..0x8043fa78)
        tri_offset = G::kBoxTriangles, line_offset = G::kBoxLines;
        tri = &s.box_triangles, lines = &s.box_lines;
        break;
    case (uint32_t)CameraAlphaShape::kCylinder:                    // cbnz w8 (0x8043fc70)
        h.bind_vertex_array(G::kArrayCylinder);                    // +0x6c4 / +0x708, buffers +0x6b0 (0x8043fc74..0x8043fd3c)
        tri_offset = G::kCylinderTriangles, line_offset = G::kCylinderLines;
        tri = &s.cylinder_triangles, lines = &s.cylinder_lines;
        break;
    case (uint32_t)CameraAlphaShape::kShape1:                      // cmp w8, #1 (0x804408f8)
        h.bind_vertex_array(G::kArray1);                           // +0xa84 / +0xac8, f_809f0a20(VA+0x968) (0x80440948)
        tri_offset = G::kShape1Triangles, line_offset = G::kShape1Lines;
        tri = &s.shape1_triangles, lines = &s.shape1_lines;
        break;
    case (uint32_t)CameraAlphaShape::kShape2:                      // cmp w8, #2; b.ne return (B218)
        h.bind_vertex_array(G::kArray2);                           // +0x4e4 / +0x528, f_809f0a20(VA+0x3c8) (0x80440adc)
        tri_offset = G::kShape2Triangles, line_offset = G::kShape2Lines;
        tri = &s.shape2_triangles, lines = &s.shape2_lines;
        break;
    default:
        return;
    }
    // kind 3: inlined (0x8043fa7c..); else ubo_object_bind(item+0x10, holder, w2, 0) (0x8043fd58, 0x80440960, 0x80440af4)
    ubo_object_bind_member(item.block, job, loc, 0);
    if ((a3 & 1) == 0) {                                           // tbnz [sp+4] #0 (0x8043fbe8), tbnz w26 (0x8043fd60)
        draw_mesh(tri_offset, *tri, h);                            // br DrawElements 0x8043fc6c / f_809f0900 (0x80440bf4)
        return;
    }
    CameraAlphaDrawState st;
    st.set_h00 = true;
    st.w04_or = 1;                                                 // ldr w8, [sp, #0x30]; orr #1; str
    h.draw_state_default();                                        // f_802a2bf0 (0x804403ac, 0x80440124, ...)
    if (item.mode == 0) {                                          // ldr w8, [x26, #8]; cbz (0x8044011c)
        st.h00 = 1;                                                // mov w8, #1; strh [sp, #0x2c] (0x804403bc)
        h.draw_state_blend(st);                                    // 0x804403d0
        draw_mesh(tri_offset, *tri, h);                            // f_809f0900(PS+tri, holder, w[+0xc], 1) 0x804403e8
        st.w04_and = ~1u;                                          // and w8, w8, #0xfffffffe (0x804403f8)
        h.draw_state_blend(st);                                    // 0x80440400
        draw_mesh(line_offset, *lines, h);                         // f_809f0900(PS+lines, ..) 0x80440160
    } else {
        st.h00 = 0x101;                                            // mov w8, #0x101; strh (0x80440134)
        h.draw_state_blend(st);                                    // 0x80440148
        draw_mesh(tri_offset, *tri, h);                            // 0x80440160
    }
}

void camera_alpha_depth_draw(const CameraAlphaRenderer& x, const CameraAlphaShapes& s, const JobHolder& job,
                             uint32_t view, uint32_t a3, CameraAlphaHooks& h) {
    const CameraAlphaView& v = view_element(x, view);              // 0x80292f10..0x80292f2c, 0x80292f4c
    const OcclusionProgramSet& set = *x.draw_programs;             // ldr x8, [x0, #0x80]; ldr x8, [x8, #8]
    const OcclusionProgram& p = (a3 & 1) ? set.variations[set.count > 1 ? 1 : 0]   // tbnz w3, #0; cmp w9, #1; csel hi
                                         : *set.base;              // ldr x21, [x8, #0x10]
    h.bind_program(p);                                             // shader_program_bind 0x80292f44
    ubo_object_bind_member(v.block, job, location(p.uniform_locations, 0), 0);   // ubo_object_bind_uniform 0x80292f6c
    ubo_object_bind_member(x.results, job, location(p.storage_locations, 0), 0); // ubo_object_bind 0x80292f8c
    const int64_t n = (int32_t)x.depth_count;                      // ldrsw x8, [x22, #0x58]; cbz w8
    for (int64_t i = 0; i != n; i++)                               // add x23, x22, x8, lsl #3: the end pointer
        camera_alpha_item_draw(*x.depth_items[i], s, job, item_location(p), a3 & 1, h);   // bl f_8043f950 0x80292fe4
}

void camera_alpha_colour_draw(const CameraAlphaRenderer& x, const CameraAlphaShapes& s, const JobHolder& job,
                              uint32_t view, uint64_t texture, uint32_t a4, CameraAlphaHooks& h) {
    const CameraAlphaView& v = view_element(x, view);              // 0x8043f6c0..0x8043f6e4, 0x8043f714
    const OcclusionProgramSet& set = *x.draw_programs;             // 0x8043f6e0..0x8043f6f0
    const uint32_t k = a4 & (set.count > (a4 & 1u) ? 1u : 0u);     // and w9, w4, #1; cmp w10, w9; cset hi; and w9, w4, w9
    const OcclusionProgram& p = set.variations[k];                 // umaddl x21, w9, #0x170, [P8+0x20]
    h.bind_program(p);                                             // 0x8043f70c
    ubo_object_bind_member(v.block, job, location(p.uniform_locations, 0), 0);   // 0x8043f734
    ubo_object_bind_member(x.results, job, location(p.storage_locations, 0), 0); // 0x8043f754
    if (texture != 0) h.bind_texture(p, texture);                  // cbz x23; shader_program_texture_bind 0x8043f76c
    const int64_t n = (int32_t)x.colour_count;                     // ldrsw x8, [x22, #0x68]; cbz w8
    for (int64_t i = 0; i != n; i++)
        camera_alpha_item_draw(*x.colour_items[i], s, job, item_location(p), a4 & 1, h);   // bl f_8043f950 0x8043f7cc
}

void pass_camera_alpha(const CameraAlphaInput& in, const JobHolder& job, uint32_t view, CameraAlphaHooks& h) {
    const CameraAlphaRenderer& x = *in.renderer;
    // ---- 1. the compute dispatch, every frame (0x80291fe4..0x80292078) ----
    const CameraAlphaView& v = view_element(x, view);              // 0x80291ffc..0x80292004
    const OcclusionProgram& cs = *x.compute_programs->base;        // [[[X+0x88]+8]+0x10]
    h.bind_program(cs);                                            // 0x80292018
    ubo_object_bind_member(v.block, job, location(cs.uniform_locations, 0), 0);   // ubo_object_bind_uniform 0x80292038
    ubo_object_bind_member(x.results, job, location(cs.storage_locations, 0), 0); // ubo_object_bind 0x80292058
    h.dispatch_compute();                                          // DispatchCompute(cmd, 1, 1, 1) 0x80292078
    // ---- 2. the gate (0x8029207c..0x80292090) ----
    if ((x.flags & CameraAlphaRenderer::kDrawBit) == 0) return;    // ldrb w8, [x24, #0x28]; tbz w8, #1
    if (x.depth_count == 0) return;                                // ldr w8, [x24, #0x58]; cbz
    if (x.colour_count == 0) return;                               // ldr w8, [x24, #0x68]; cbz
    // ---- 3. the targets (0x80292094..0x80292148) ----
    OcclusionTargetDesc desc;
    desc.name = kColourName;                                       // str x11, [sp, #0x2b8]
    desc.format = kColourFormat, desc.type = 1;                    // x12 = 0x1_0000001e
    desc.width = v.width, desc.height = v.height;                  // ldp w9, w10, [x22, #0x98]
    desc.depth = 1, desc.mips = 1;                                 // str x20 (0x100000001), [sp, #0x2d0]
    desc.w30 = 4;                                                  // str w28 (4), [sp, #0x2e8]
    const OcclusionTargetFields f = h.alloc_target(desc);          // dta_alloc 0x802920f4
    desc.name = kDepthName;                                        // str x10, [sp, #0x2b8]
    desc.format = kDepthFormat;                                    // x11 = 0x1_0000005c
    desc.width = v.width, desc.height = v.height;                  // ldp w8, w9, [x22, #0x98] (re-read)
    (void)h.alloc_target(desc);                                    // dta_alloc 0x80292148
    h.setup_colour_view();                                         // blr [[sp+0x2b8]+0x10] 0x8029239c
    h.setup_depth_view();                                          // blr [[sp+0x1b0]+0x10] 0x80292568
    // ---- 4. the size from the colour view (0x8029256c..0x802925b4; the level byte +0xde is 0) ----
    OcclusionTarget target;
    target.colour = true;                                          // stp x20 (the colour view), xzr, [x29, #-0x70]
    {
        const uint32_t level = 0;                                  // ldrb w9, [x8, #0xde]: 0 (0x8029220c)
        const uint32_t ws = (uint32_t)f.width >> level;            // lsr w10, w10, w9
        const uint32_t wi = ws > 1 ? ws : 1;                       // cmp w10, #1; csinc hi
        const uint32_t h0 = f.target == kTarget2DArray ? f.height : 1;   // cmp w10, #3; csinc eq
        const uint32_t hs = (uint32_t)f.height >> level;           // lsr w8, w8, w9
        const uint32_t hi = h0 > hs ? h0 : hs;                     // cmp w10, w8; csel hi
        target.width = (float)wi;                                  // ucvtf s0
        target.height = (float)hi;                                 // ucvtf s1
    }
    // ---- 5. the draw state, the viewport, the clear (0x802925b8..0x8029269c) ----
    h.draw_state_default();                                        // f_802a2bf0 0x802925b8
    CameraAlphaDrawState st;
    st.w04_and = ~1u;                                              // and w8, w8, #0xfffffffe; str [sp, #0x140]
    OcclusionViewport vp;
    vp.x0 = FLT_MAX, vp.y0 = FLT_MAX;                              // [sp+0x118] = 0x7f7fffff_7f7fffff
    vp.x1 = -FLT_MAX, vp.y1 = -FLT_MAX;                            // [sp+0x120] = 0xff7fffff_ff7fffff
    vp.mode = in.viewport_mode;                                    // str w8, [sp, #0x128]
    vp.depth_near = 0.0f, vp.depth_far = 1.0f;                     // stur x9 (0x3f800000_00000000), [sp+0x12c]
    const uint32_t mode = (uint32_t)vp.mode;
    const float w = target.width, hh = target.height;              // ldp s1, s0, [x29, #-0x88] / ldp s0, s1
    if (mode == 0 || mode - 3u < 3u) {                             // cbnz w8; sub w9, w8, #3; cmp #3; b.lo (B61)
        if (!(w > 0.0f)) vp.x0 = w, vp.x1 = 0.0f;                  // fcmp s1, #0.0; b.le B67 (fmov s2, s1; movi d1)
        else vp.x0 = 0.0f, vp.x1 = w;                              // movi d2 #0
        vp.y0 = hh > 0.0f ? 0.0f : hh;                             // fcmp s0, #0.0; fcsel s4, s3, s0, gt
        vp.y1 = a64::fmaxnm(hh, 0.0f);                             // fmaxnm s0, s0, s3
    } else if (mode - 1u < 2u) {                                   // sub w8, w8, #1; cmp #2; b.hs B22 (B62)
        vp.x0 = hh > 0.0f ? 0.0f : hh;                             // fcmp s1, #0.0; fcsel s2, s3, s1, gt (B63)
        vp.x1 = a64::fmaxnm(hh, 0.0f);                             // fmaxnm s1, s1, s3
        vp.y0 = w > 0.0f ? 0.0f : w;                               // B21 with s0 = w
        vp.y1 = a64::fmaxnm(w, 0.0f);
    }
    h.viewport_scissor(vp, target);                                // draw_viewport_scissor 0x80292648
    h.draw_state_blend(st);                                        // draw_state_blend 0x80292654
    OcclusionClearValues clear;
    for (int k = 0; k < 33; k++) clear.values[k] = 1.0f;           // stp x8, x8 (0x3f800000_3f800000) x 8; str x8 (0x3f800000)
    h.rt_setup(target, vp, 0x101, 0x101, clear);                   // pass_rt_setup 0x8029269c
    // ---- 6. the depth items (0x802926a0..0x802926c4) ----
    camera_alpha_depth_draw(x, *in.shapes, job, view, 0, h);       // f_80292ef0(X, holder, w26, 0) 0x802926b0
    h.end_target();                                                // blr [[x29-0x90]+0x28] 0x802926c4
    // ---- 7. the barrier, the colour pass's state and target (0x802926c8..0x80292858) ----
    // the slots +0x20..+0x58 and +0x60: the colour view (+0x20) is always set, so the barrier is always issued
    h.barrier((in.barrier_flags & 2) ? kBarrier | kBarrierExtra : kBarrier);   // tst w8, #2; csel w1, 0x12, 0x112, eq
    st.set_w1c = true, st.w1c = 0xe;                               // str w8 (0xe), [sp, #0x158]
    st.set_b65 = true, st.b65 = 0;                                 // strb wzr, [sp, #0x1a1]
    st.set_h00 = true, st.h00 = 1;                                 // strh w28 (1), [sp, #0x13c]
    h.draw_state_blend(st);                                        // 0x80292780
    h.push_target(kTargetName);                                    // f_802aa8f0 0x80292844 (a slot set: [g_84c9dad0])
    h.set_render_targets();                                        // draw_set_render_targets 0x80292858
    // ---- 8. the colour items, the end (0x8029285c..0x80292c2c) ----
    const uint64_t texture = h.colour_texture();                   // sp+0x18 from the colour block (0x8029285c..0x802929cc)
    camera_alpha_colour_draw(x, *in.shapes, job, view, texture, 0, h);   // f_8043f6a0(X, holder, w26, sp+0x18, 0) 0x802929d0
    h.end_target();                                                // blr [[x29-0x90]+0x28] 0x80292ad8
    h.free_targets();                                              // dta_free 0x80292c20, 0x80292c2c
}

}  // namespace hr::port::render
