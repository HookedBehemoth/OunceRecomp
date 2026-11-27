// Verified against pass_occlusion_depth 0x802ad740..0x802adf18 (with depth_grid_pass_bind 0x8067e350), f_80684a40, f_80684b20, f_80684990 and f_80684790 by line and by differential test (tests/occlusion_depth, tests/occlusion_queries) on 2026-11-27: 10 deviations fixed
// (the list in occlusion_depth.cpp's head; 20000 cases a seed, seeds 1..3, 0 differ)
//
// pass_occlusion_depth 0x802ad740 (502 instructions, 0x802ad740..0x802adf18) and its query callback f_80684a10 ->
// f_80684a40 -> f_80684b20 (with the default query bind f_80684790): agl::utl::DepthBufferEx's occlusion depth
// (256x144 at Kokiri) and the occlusion queries drawn into it. W3 of docs/graphics/frame-passes.md.
//
// Caller: pass_vegetation_compute 0x802915d8..0x8029161c: x0 = DBX = the depth buffer object of the view set
// ([[x23+0x1b70]+0x10] + 0x53d8 * (w22 < [..+8] ? w22 : 0) + 0x1c0), x1 = the holder (command buffer at +0xd8),
// x2 = the callback object {vtable g_84babe90 (f_80684a10 at +0x10 / sp+0x20), self}, x3 = the view element.
//
// pass_occlusion_depth, in order (C, the listing; the asm addresses):
//  1. The depth target: dta_alloc([g_84ca9c68], holder, &desc, 1) with desc {"agl::utl::DepthBufferEx::
//     OcclusionDepthBuffer", agl format 0x5c, type 1, w[DBX+0x37bc] << 3, w[DBX+0x37c0] << 3, depth 1, mips 1, 0..}
//     (0x802ad764..0x802ad7d4); its view object at sp+0x148 (f_80264e70(view, block, 0, 0): the view's texture fields
//     +0x48 width, +0x4a height, +0x52 target, +0xde level, copied from the block). The render target object at sp+0xe0
//     (vtable [g_84ca9c70]+0x10) holds the depth view at +0x60 (0x802ad8b4).
//  2. The view size (0x802ad8c0..0x802ad8ec): w = max(width >> level, 1); h = max(target == 3 ? height : 1,
//     height >> level) (csinc / csel hi: unsigned; the shifts by register: level & 31); ucvtf into the target's
//     +0x08 / +0x0c and +0x18 / +0x1c.
//  3. With b[DBX+0xd] bit 6 (0x802ad8fc tbnz): a colour target too, desc {"agl::utl::DepthBufferEx::
//     OcclusionColorBuffer", format 0x1a, type 1, same size, depth 1, mips 1} (0x802ade1c..0x802ade50); the colour view
//     object at sp+0x250 (constructed at 0x802ad7d8..0x802ad888 on every path) set up by f_809ec680(colour view, block,
//     b[view+0xde], h[view+0xdc]) (its own initial bytes: 0, 0) and put at the target's +0x20 (0x802ade70). The size is
//     re-read from the depth view ([sp+0x140], 0x802ade6c..0x802ade94, then 0x802ad904..): the same size. The colour
//     flag of steps 5 and 7 is the colour block != null (0x802ad998, 0x802adbb8).
//  4. The viewport object at sp+0xb8 (vtable [g_84ca9cf0]+0x10): bounds {FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX},
//     +0x18 the mode [[g_84cb4c38]], +0x1c 0.0, +0x20 1.0 (0x802ad910..0x802ad958). Mode 0 or 3..5: (x0, y0, x1, y1)
//     = (0, h > 0 ? 0 : h (fcsel gt), w, fmaxnm(h, 0)); modes 1, 2: the same with w and h swapped; other modes keep the
//     bounds (0x802ad95c..0x802ad980, 0x802addfc..0x802ade18). draw_viewport_scissor(&vp, holder, &target).
//  5. pass_rt_setup(&target, holder, &vp, 0, 0x100 + (colour target ? 1 : 0), &clear) with clear = 8 colours
//     {0.0, 0.0, 0.0, 1.0} then 1.0, 0 (sp+0x30..+0xb8: stp xzr, x8 = 0x3f800000_00000000) (0x802ad994..0x802ad9e0).
//  6. With h[DBX+0x10] bit 1 (0x802ad9e8): the occluder draw (0x802ad9ec..0x802adbb0):
//     - the draw state: f_802a2bf0's default, then +0 halfword = 0x101, +4 word = 0, +0x1c word = 0; draw_state_blend;
//     - the program P = [[[[[g_84caa4a8]+0x10]+0x790]+8]+0x10] (system program 242 "depth_buffer_ex_draw_occlusion",
//       archive 0 agl_common.sharcb, variation 0); shader_program_bind;
//     - depth_grid_pass_bind(DBX, holder, P, b[DBX+0x14]) (0x8067e350): three binds by P's slots (system program 242's
//       case 0x80b74438: uniform 0 AglDepthBufferExView; storage 0 AglDepthBufferExWork, 1 AglOcclusionDepthData),
//       each ubo_object_bind's body (inlined for the first two): DBX+0x2a98 at w[[P+0x50]], element 0; DBX+0x2b20 at
//       w[[P+0x60]], element 0; then, unless w3 == -1 (0x8067e5dc: never, w3 is a byte), DBX+0x2bb0 + 0x90 * w3 at
//       w[[P+0x60] + (w[P+0x58] >= 2 ? 0x10 : 0)], element 0 (the tail call 0x8067e758);
//     - the quad geometry: the vertex attrib / stream states [g_84ca9c38] + 0x124 / + 0x168, its vertex buffers
//       ([g_84ca9c38]+0x110 count, +0x118 array);
//     - the quad mesh M = [g_84ca9c30] (+0x76c primitive, +0x768 index type, +0x790 count, +0x798 index buffer): no
//       draw when the count is 0 (0x802adb44); with n = w[DBX+0x37c0] * w[DBX+0x37bc] (32-bit): n < 2 (unsigned)
//       DrawElements, else DrawElementsInstanced(.., 0, 0, n).
//  7. The callback [[x2]](x2, {holder, DBX, x3, colour target}) (vtable slot 0; 0x802adbb8..0x802adbe0), then the
//     target's end (holder +0x118 stack pop, pass_set_rt_b) and the targets' dta_free (colour first); the views'
//     release.
//
// The queries: f_80684a10 (x1 = the record) = f_80684a40(Q = [[[g_84c9e880]+0x58]+8], holder, view element, colour
// target). f_80684a40: S = [Q+0x48]; nothing without S. w[S] bit 5 = the colour flag, written from x3 bit 0
// (0x80684a64..0x80684a7c); when bits 0 and 1 are set: the draw state f_802a2bf0's default, then +0 halfword = 1,
// +4 word = 0, +0x1c word = w[S] bit 5 ? 0xf : 0, +0x6e byte = 1; draw_state_blend; any = f_80684b20(S, holder,
// b[view element + 8], 1); b[Q+0x70] |= (any & 1) ? 6 : 2; else b[Q+0x70] |= 2.
//
// f_80684b20(S, holder, view v, a3) (960 instructions):
//  - SetPointSize(f[S+0xb0]); the objects: pointers [S+0x10] (count w[S+8]); none: returns false, no barrier.
//  - The view block V = [S+0xa8] + 0xa0 * (v < w[S+0xa0] ? v : 0) (its uniform object at V+0x18); the view mask
//    (1 << (v & 31)) & 0xffff.
//  - Per object O (index i), when h[O+0x12] & the mask: with a3 bit 0, ResetCounter(cmd, 1) (inline 0x8001054c when
//    [[g_84ca2dd8]]); the test vfunc +0x28 (O, V+8): the default 0x8356b630 (g_84cb5938) skips it; when it returns
//    bit 0 the special bind (program [[[g_84caa4a8]+0x10]+0x430]+8: +0x20 + (w[+0x18] >= 3 ? 0x2e0 : 0); the states
//    [g_84ca9c38]+0xa84 / +0xac8, f_809f0a20([g_84ca9c38]+0x968), shader_program_bind, f_809f0900(M+0x760, holder, 0,
//    1); the bound program forgotten) and no draw; else the program: vfunc +0x30 (default 0x80684990 = g_84cb5940,
//    inlined: [[[g_84caa4a8]+0x10]+0x430]+8: +0x20 + (w[+0x18] >= 2 ? 0x170 : 0): system program 134
//    "occlusion_query", archive 1 agl_technique.sharcb, variation 2); when it differs from the bound one, the vfunc
//    +0x38 (O, holder, V+0x18) (never inlined; default f_80684790: the program by vfunc +0x30 again;
//    shader_program_bind; ubo_object_bind_uniform(V+0x18) at P's uniform entry 0 "View"; the states
//    [g_84ca9c38]+0x6c4 / +0x708 and the buffers +0x6b0 / +0x6b8) and the bound program = vfunc +0x30 called again
//    (0x80684f40, the default too); the draw vfunc +0x40: the default 0x8356b640 (g_84cb5948) inlined: the program
//    (vfunc +0x30 once more, the default inlined), S+0x18 element i bound at P's uniform entry (w[P+0x48] >= 4 ? 3 :
//    0) (ubo_object_bind's body inlined; entry 3 "Cylinder") and DrawElements of the unit mesh [g_84ca9c30] + 0x23c0 +
//    0x68 * (b[O+0x10] <= 2 ? b[O+0x10] : 0) (+8 index type, +0xc primitive, +0x30 count (none at 0), +0x38 buffer);
//    else the vfunc (O, holder, S+0x18, i). Then (after the special bind too) with a3 bit 0: the mark byte [O+0x20][k]
//    |= 1 with k = h[O+0xc] * b[O+0xf] (0 when >= w[O+0x18]), and ReportCounter(cmd, SAMPLES_PASSED, address(O+0x50)
//    + b[O+0xf] * h[O+0xc] * 0x20) (inline words 0x911e0002 0x200406c0 when [[g_84ca2dd8]] and w[cmd+0x18] == 0).
//  - After the objects: Barrier(cmd, 8). Returns count != 0.
//
// The draws, the target's GPU objects and the engine's object construction stay hooks (the engine's graphics calls);
// the port decides what is drawn, where and with what (sizes, the viewport, the clear, the states, the programs, the
// binds' locations and elements, the counts, the per-object choices). Not reproduced: the program lock word +0x14
// before each bind (ldapr / ldseta, f_80654d70 or the sleep loop; it orders the program's lazy setup, no value); the
// inline command-word paths when [[g_84ca2dd8]] != 0 (inside the hooks and command_bind_* of the binds).
#pragma once

#include <cstdint>

#include "port/render/job_record_types.h"
#include "port/render/occlusion_gated_draw_types.h"

namespace hr::port::render {

/// An agl shader program object's binding tables (the fields read here)
struct OcclusionProgram {
    uint32_t uniform_count = 0;               // +0x48
    const uint32_t* uniform_locations = nullptr;  // +0x50: 16-byte entries, the location word first (entry k at [4 k])
    uint32_t storage_count = 0;               // +0x58
    const uint32_t* storage_locations = nullptr;  // +0x60: likewise
    static constexpr uint32_t kEntryWords = 4;
};

/// A program variation set (the holder [prog+8]): +0x10 variation 0, +0x18 the count of +0x20's, +0x20 variations 1..
struct OcclusionProgramSet {
    const OcclusionProgram* base = nullptr;       // +0x10
    uint32_t count = 0;                           // +0x18
    const OcclusionProgram* variations = nullptr; // +0x20: variation 1 + k at [k] (0x170 apart in the engine)
};

/// DepthBufferEx (DBX): the fields pass_occlusion_depth reads
struct DepthBufferEx {
    uint8_t flags_0d = 0;        // +0x0d: bit 6 a colour target
    uint16_t flags_10 = 0;       // +0x10: bit 1 the occluder draw
    uint8_t slot_14 = 0;         // +0x14: the result slot the occluder reads (the older one; +0x13 the newer)
    uint32_t grid_x = 0;         // +0x37bc
    uint32_t grid_y = 0;         // +0x37c0
    UniformObject view;          // +0x2a98: uniform "AglDepthBufferExView" (depth_grid_camera_write's block)
    UniformObject work;          // +0x2b20: storage "AglDepthBufferExWork" (0x5b40 bytes)
    /// +0x2bb0 + 0x90 k: storage "AglOcclusionDepthData" (0x3970 bytes each; two in the engine, the index unbounded)
    const UniformObject* slots = nullptr;
    static constexpr uint8_t kColourTargetBit = 1u << 6;
    static constexpr uint16_t kOccluderDrawBit = 1u << 1;
};

/// dta_alloc's target description (0x38 bytes; +0x20..+0x2c zero, +0x34 unwritten)
struct OcclusionTargetDesc {
    const char* name = nullptr;      // +0x00
    uint32_t format = 0;             // +0x08: agl format (0x5c depth, 0x1a colour; W4: 0x1e colour)
    uint32_t type = 1;               // +0x0c
    uint32_t width = 0, height = 0;  // +0x10, +0x14
    uint32_t depth = 1, mips = 1;    // +0x18, +0x1c
    uint32_t w30 = 0;                // +0x30 (pass_occlusion_depth 0; W4 4)
};

/// The depth view's texture fields the pass reads back (f_80264e70 copies them from the allocated block)
struct OcclusionTargetFields {
    uint16_t width = 0, height = 0;   // +0x48, +0x4a
    uint16_t target = 0;              // +0x52
    uint8_t level = 0;                // +0xde
};

/// The render target object (sp+0xe0): the fields the port sets
struct OcclusionTarget {
    float width = 0, height = 0;      // +0x08 / +0x18, +0x0c / +0x1c
    bool colour = false;              // +0x20: the colour view, set on the colour path (b[DBX+0xd] bit 6) even when
                                      // its block is null (else 0); +0x60 the depth view
};

/// The viewport object (sp+0xb8): vtable, the bounds, the mode, the depth range
struct OcclusionViewport {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;   // +0x08..+0x14
    int32_t mode = 0;                        // +0x18: [[g_84cb4c38]]
    float depth_near = 0, depth_far = 1;     // +0x1c, +0x20
};

/// pass_rt_setup's clear values (sp+0x30..+0xb7): 8 colours (0, 0, 0, 1.0), then 1.0, then 0
struct OcclusionClearValues {
    float values[34] = {};
};

/// The draw state's edits after f_802a2bf0's default (then draw_state_blend)
struct OcclusionDrawState {
    uint16_t h00 = 0;                  // +0x00 halfword (0x101: depth test and write; 1: test only, I)
    bool set_w04 = false;
    uint32_t w04 = 0;                  // +0x04
    uint32_t w1c = 0;                  // +0x1c: the colour write mask
    bool set_b6e = false;
    uint8_t b6e = 0;                   // +0x6e
};

struct OcclusionDepthHooks {
    virtual ~OcclusionDepthHooks() = default;
    /// dta_alloc of the depth target and its view's set-up (f_80264e70(sp+0x148, block, 0, 0)); the view's fields
    virtual OcclusionTargetFields alloc_depth_target(const OcclusionTargetDesc& d) = 0;
    /// dta_alloc of the colour target and f_809ec680 on the colour view; returns the block != null
    virtual bool alloc_colour_target(const OcclusionTargetDesc& d) = 0;
    virtual void viewport_scissor(const OcclusionViewport& vp, const OcclusionTarget& t) = 0;   // draw_viewport_scissor
    virtual void rt_setup(const OcclusionTarget& t, const OcclusionViewport& vp, uint32_t clear,
                          const OcclusionClearValues& values) = 0;                            // pass_rt_setup (x3 0)
    virtual void draw_state(const OcclusionDrawState& s) = 0;                             // f_802a2bf0, the edits, draw_state_blend
    virtual void bind_program(const OcclusionProgram& p) = 0;                             // shader_program_bind
    virtual void bind_quad_geometry() = 0;            // the states [g_84ca9c38]+0x124 / +0x168 and its vertex buffers
    virtual void draw_quad() = 0;                     // M's DrawElements
    virtual void draw_quad_instanced(uint32_t n) = 0; // M's DrawElementsInstanced(.., 0, 0, n)
    virtual void callback(bool colour_target) = 0;    // [[x2]](x2, {holder, DBX, x3, colour target})
    virtual void end(bool colour_target) = 0;         // the target's end, the frees (the colour block's with it)
};

/// pass_occlusion_depth's inputs outside DBX
struct OcclusionDepthInput {
    const DepthBufferEx* dbx = nullptr;
    const OcclusionProgramSet* program_242 = nullptr;   // [[[[g_84caa4a8]+0x10]+0x790]+8]
    int32_t viewport_mode = 0;                          // [[g_84cb4c38]]
    uint32_t quad_index_count = 0;                      // w[[g_84ca9c30]+0x790]: 0 no draw
};

/// pass_occlusion_depth 0x802ad740
void pass_occlusion_depth(const OcclusionDepthInput& in, const JobHolder& job, OcclusionDepthHooks& hooks);

/// depth_grid_pass_bind 0x8067e350 (DBX, holder, P, w3): the three binds
void depth_grid_pass_bind(const DepthBufferEx& dbx, const JobHolder& job, const OcclusionProgram& p, uint32_t slot);

/// A query object's fields (the objects [S+0x10])
struct OcclusionQueryObject {
    /// vfuncs +0x28, +0x30, +0x38, +0x40 (guest addresses)
    uint64_t vtable_test = 0, vtable_program = 0, vtable_bind = 0, vtable_draw = 0;
    uint16_t report_c = 0;     // +0x0c
    uint8_t report_f = 0;      // +0x0f
    uint8_t kind = 0;          // +0x10: the unit mesh
    uint16_t view_mask = 0;    // +0x12
    uint32_t marks = 0;        // +0x18: the mark array's length
    uint8_t* mark_bytes = nullptr;   // [+0x20]
    uint64_t report_address = 0;     // nvnBufferGetAddress(O+0x50)
};
constexpr uint64_t kQueryTestDefault = 0x8356b630, kQueryProgramDefault = 0x80684990, kQueryBindDefault = 0x80684790,
                   kQueryDrawDefault = 0x8356b640;

/// A view element of the query set ([S+0xa8] + 0xa0 v)
struct OcclusionQueryView {
    UniformObject block;       // +0x18: the view's uniform object ("View")
    static constexpr uint32_t kStride = 0xa0;
};

/// The query set S = [Q+0x48]
struct OcclusionQuerySet {
    uint32_t flags = 0;                      // +0x00: bits 0, 1 run; bit 5 the colour flag (written)
    uint32_t count = 0;                      // +0x08 (the loop's end: objects + sxtw count)
    OcclusionQueryObject* const* objects = nullptr;   // +0x10: pointers
    UniformObject objects_block;             // +0x18: element i per object
    uint32_t views = 0;                      // +0xa0
    const OcclusionQueryView* view_blocks = nullptr;  // [+0xa8]
    float point_size = 0;                    // +0xb0
};

struct OcclusionQueryHooks {
    virtual ~OcclusionQueryHooks() = default;
    virtual void draw_state(const OcclusionDrawState& s) = 0;
    virtual void point_size(float s) = 0;
    virtual void reset_counter() = 0;                                  // ResetCounter(cmd, 1)
    virtual bool test(uint32_t i, const OcclusionQueryView& v) = 0;    // a non-default vfunc +0x28 (O, V+8): bit 0
    virtual void special_bind(const OcclusionProgram& p) = 0;          // the test's bind (states, f_809f0a20, program, f_809f0900)
    virtual const OcclusionProgram* program(uint32_t i) = 0;           // a non-default vfunc +0x30 (O)
    virtual void bind_view(uint32_t i, const OcclusionQueryView& v) = 0;   // a non-default vfunc +0x38 (O, holder, V+0x18)
    virtual void bind_program(const OcclusionProgram& p) = 0;          // shader_program_bind (default +0x38)
    virtual void bind_query_geometry() = 0;                            // the states +0x6c4 / +0x708, buffers +0x6b0 / +0x6b8
    virtual void draw_mesh(uint32_t kind) = 0;                         // the unit mesh's DrawElements
    virtual void draw(uint32_t i) = 0;                                 // a non-default vfunc +0x40 (O, holder, S+0x18, i)
    /// nvnBufferGetAddress(O+0x50) (the port's report_address), ReportCounter(cmd, SAMPLES_PASSED, address)
    virtual void report_counter(uint32_t i, uint64_t address) = 0;
    virtual void barrier(uint32_t bits) = 0;
};

struct OcclusionQueryInput {
    OcclusionQuerySet* set = nullptr;                   // [Q+0x48] (null: nothing)
    uint8_t* q_flags_70 = nullptr;                      // Q+0x70
    const OcclusionProgramSet* program_134 = nullptr;   // [[[g_84caa4a8]+0x10]+0x430]+8
    const uint32_t* unit_mesh_counts = nullptr;         // w[[g_84ca9c30] + 0x23c0 + 0x68 k + 0x30], k 0..2
    uint8_t view = 0;                                   // b[view element + 8]
    bool colour_target = false;
};

/// f_80684a40 with f_80684b20 and the default vfuncs (f_80684990, f_80684790, 0x8356b640)
void occlusion_queries(const OcclusionQueryInput& in, const JobHolder& job, OcclusionQueryHooks& hooks);

/// f_80684b20 (S, holder, v, a3): the per-object loop; returns count != 0
bool occlusion_query_draw(OcclusionQuerySet& s, const OcclusionProgramSet& programs, const uint32_t* unit_mesh_counts,
                          const JobHolder& job, uint32_t view, uint32_t a3, OcclusionQueryHooks& hooks);

}  // namespace hr::port::render
