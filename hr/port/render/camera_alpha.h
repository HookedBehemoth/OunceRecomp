// Verified against f_80291fc0 0x80291fc0..0x80292ef0, f_80292ef0, f_8043f6a0 and f_8043f950 by line and by differential
// test (tests/camera_alpha) on 2026-11-27 (the deviations fixed are listed in camera_alpha.cpp's head).
//
// The active camera alpha renderer: W4 of docs/graphics/frame-passes.md (the 80x45 pair). The object X = [ctx+0xaf8]
// (0x128 bytes; new + f_80ecd530 + dynres_timing_block_create 0x80c54a20 from texdata_model_procedural 0x80ddafa0..;
// its programs "active_camera_alpha_renderer" (X+0x80) and "active_camera_alpha_renderer_cs" (X+0x88), found by name
// at 0x80c54bc8 / 0x80c54c00). Called from pass_vegetation_compute 0x80291660..0x80291670: x0 = X, x1 = the holder,
// w2 = the view index (x3 = sp+0x10, never read).
//
// f_80291fc0 (X, holder, v), in order (C, the listing):
//  1. Every frame: the compute program P = [[X+0x88]+8]+0x10 (variation 0) bound; the view element V = [X+0x38] +
//     0xa0 (v < w[X+0x30] ? v : 0) (unsigned compare, smaddl), its uniform object V+0x10 bound at P's uniform entry 0
//     (ubo_object_bind_uniform); the result block X+0x90 (0x2000 bytes, two copies) at P's storage entry 0
//     (ubo_object_bind); DispatchCompute(cmd, 1, 1, 1) (0x80292008..0x80292078).
//  2. The gate (0x8029207c..0x80292090): X+0x28 bit 1, w[X+0x58] != 0 (depth items), w[X+0x68] != 0 (colour items).
//  3. The targets: dta_alloc([g_84ca9c68], holder, {"Color", agl format 0x1e, type 1, w[V+0x98], w[V+0x9c], 1, 1,
//     +0x20 0, +0x28 0, +0x30 4}, 1), then {"Depth", 0x5c, ...} the same (0x80292094..0x80292148). The render target
//     object (x29-0x90, vtable [g_84ca9c70]+0x10) holds the colour view (sp+0x2b8) at +0x20 and the depth view (sp+0x1b0)
//     at +0x60; both views are built inline from the blocks, then their vfunc +0x10 (0x8026fc30 colour, 0x80264bb0
//     depth).
//  4. The target size from the colour view: w = max(h[block+0x40] >> level, 1), h = max(target == 3 ? h[+0x42] : 1,
//     h[+0x42] >> level), with the level byte view+0xde = 0 (the inlined constructor's qword 0xff at +0xd8, 0x8029220c;
//     the set-level branches 0x80292c50 / 0x80292c84 compare with the same 0 and are never taken) (0x8029256c..0x802925b4).
//  5. f_802a2bf0's default draw state, +4 &= ~1; the viewport (vtable [g_84ca9cf0]+0x10, bounds FLT_MAX / -FLT_MAX, mode
//     [[g_84cb4c38]], depth 0..1; modes 0, 3..5 and 1..2 set the bounds, others keep them); draw_viewport_scissor;
//     draw_state_blend; pass_rt_setup(target, holder, vp, 0x101, 0x101, 32 x 1.0, 1.0, 0) (0x802925b8..0x8029269c).
//  6. f_80292ef0(X, holder, v, 0): the depth items; the target's vfunc +0x28 (0x802801f0: the holder's target pop).
//  7. Barrier(cmd, w[[g_84ca2d60]+0x9cc] bit 1 ? 0x112 : 0x12) when any target slot is set (always: the colour view at
//     +0x20); the draw state +0x1c = 0xe, +0x65 = 0, +0 = 1, draw_state_blend; f_802aa8f0(holder, target, name) with
//     the name [g_84c9dad0] ("", the "Empty" choice 0x83d76dae only without targets); draw_set_render_targets(target,
//     holder, 0, 0) (0x802926c8..0x80292858).
//  8. The colour target's texture object (sp+0x18, built inline from the colour block, 0x8029285c..0x802929cc);
//     f_8043f6a0(X, holder, v, &texture, 0): the colour items; the target's vfunc +0x28; dta_free colour, then depth.
//
// f_80292ef0 (X, holder, v, a3) / f_8043f6a0 (X, holder, v, texture, a4): the draw program from P8 = [[X+0x80]+8]:
// f_80292ef0 a3 bit 0 ? [P8+0x20] + (w[P8+0x18] > 1 ? 0x170 : 0) : [P8+0x10]; f_8043f6a0 [P8+0x20] + 0x170 * (a4 bit 0
// and w[P8+0x18] > (a4 & 1)); bound; V+0x10 at its uniform entry 0, X+0x90 at its storage entry 0; f_8043f6a0 then
// shader_program_texture_bind(P, holder, 0, texture) when texture != 0; then per item of X+0x60 (count w[X+0x58],
// sxtw) / X+0x70 (w[X+0x68]): f_8043f950(item, holder, P's uniform entry (w[P+0x48] > 1 ? 1 : 0), a & 1).
//
// f_8043f950 (item, holder, location, a3): by w[item+0xc]: 3 the vertex array VA+0x1e8 (inline: its attribute / stream
// states +0x304 / +0x348 and buffers +0x2f0 / +0x2f8) and the item's block bind inlined (ubo_object_bind's body); 0
// VA+0x5a8 (inline) and ubo_object_bind; 1 VA+0x968, 2 VA+0x3c8 (the states, f_809f0a20) and ubo_object_bind; any
// other kind: nothing. The block is item+0x10 at the location word, element 0. Then with a3 bit 0 clear the shape's
// triangle mesh (PS+0x760 / +0x2490 / +0x1850 / +0x2f40 for kinds 3 / 0 / 1 / 2: DrawElements when its count is not 0,
// inline or f_809f0900(mesh, holder, w[mesh+0xc], 1)); with a3 bit 0 set: w[item+8] == 0: the draw state +0 = 1, +4
// |= 1, the triangles, +4 &= ~1, the line mesh (PS+0x7c8 / +0x25c8 / +0x18b8 / +0x3078); else +0 = 0x101, +4 |= 1,
// the triangles. f_80291fc0 passes a3 = 0 to both (the a3 path is pass_copy_color_buffer 0x80697370's, through
// f_8043f6a0 at 0x80697bdc).
//
// The condition (who fills the lists, C): scene_resolution_update 0x831f3200 (from gfx_system_update, every frame)
// zeroes w[X+0x68] and w[X+0x58] (0x831f32b4 / 0x831f32b8) and moves each entry E of the intrusive list X+0x40 (node
// E + w[X+0x54] = E+0xa0) into X+0x70 when w[E+8] == 0, else into X+0x60 (0x831f32c4..0x831f332c), then empties the
// list. The entries are linked by actor_model_calc 0x800cdbe0 (0x800cf068..0x800cf3a8; and its copy f_800cc4b0
// 0x800cc8dc..) for the items [C+0x28] (count w[C+0x20]) of C = [[actor+0x270]+0x108] (0x800cddb4) when C+0x48 bit 0
// and ([[g_84c9e090]+0x68] == 0 or [[g_84c9e818]+0x250] bit 4, 5 or 7) and the byte C+0x49 (== 0xff, else
// incremented past 7) (0x800cefc8..0x800cf000), [[g_84c9e740]+0x1e8] != 0, at most 0x100 a frame; it writes the
// item's block (rows of a matrix, +0x30 alpha) and h[E+0x98 + 2 copy] = its list index. X+0x28 = 2 (bit 1) is set by
// the constructor f_80ecd530 (0x80ecd554, 0x80ecd56c); no other writer found (U). The result block X+0x90 is read
// back by dynres_gpu_timing_read 0x8034f440 (the colour items' alpha +0x9c).
//
// Not reproduced (engine resource management): the descriptor-pool refcounts of the views and the texture
// (desc_register_view "countup", the [g_84ca2d60] +0x9f0 / +0x9f8 entries, the +0xa00 free lists, the +0x9d0 / +0xbd8
// mutexes, f_834bf510); the views' inline construction and destructors (vtables g_84ba9ec0 / g_84ba9ef0); the program
// lock word +0x14 before each bind (ldapr / ldseta, f_80654d70, the sleep loop); the inline command-word paths when
// [[g_84ca2dd8]] != 0 (inside the hooks and command_bind_* of the binds).
#pragma once

#include <cstdint>

#include "port/render/job_record_types.h"
#include "port/render/occlusion_depth.h"
#include "port/render/occlusion_gated_draw_types.h"

namespace hr::port::render {

/// A view element of X ([X+0x38] + 0xa0 v)
struct CameraAlphaView {
    UniformObject block;              // +0x10: the view's uniform object
    uint32_t width = 0, height = 0;   // +0x98, +0x9c: the targets' size (f_80c54ca0: 4, 4)
    static constexpr uint32_t kStride = 0xa0;
};

/// An item (an entry of the lists X+0x60 / X+0x70)
struct CameraAlphaItem {
    uint32_t mode = 0;    // +0x08: 0 in the colour list (scene_resolution_update 0x831f32d4), else the depth list
    uint32_t shape = 0;   // +0x0c: CameraAlphaShape
    UniformObject block;  // +0x10: the item's uniform object (matrix rows, +0x30 the alpha; actor_model_calc)
};

/// item+0xc
enum class CameraAlphaShape : uint32_t { kCylinder = 0, kShape1 = 1, kShape2 = 2, kBox = 3 };

/// The renderer X = [ctx+0xaf8]: the fields read
struct CameraAlphaRenderer {
    uint32_t flags = 0;                               // +0x28: bit 1 the draws (f_80ecd530 sets 2)
    uint32_t views = 0;                               // +0x30
    const CameraAlphaView* view_blocks = nullptr;     // [+0x38]
    const OcclusionProgramSet* draw_programs = nullptr;     // [[+0x80]+8]: "active_camera_alpha_renderer"
    const OcclusionProgramSet* compute_programs = nullptr;  // [[+0x88]+8]: "active_camera_alpha_renderer_cs"
    uint32_t depth_count = 0;                         // +0x58
    const CameraAlphaItem* const* depth_items = nullptr;    // [+0x60]
    uint32_t colour_count = 0;                        // +0x68
    const CameraAlphaItem* const* colour_items = nullptr;   // [+0x70]
    UniformObject results;                            // +0x90: storage, 0x2000 bytes a copy
    static constexpr uint32_t kDrawBit = 1u << 1;
};

/// An index mesh of PS = [[g_84ca9c30]] (primitive_shapes.h's PrimitiveIndexMesh fields)
struct CameraAlphaMesh {
    uint32_t index_type = 0;   // +0x08
    uint32_t primitive = 0;    // +0x0c
    uint32_t count = 0;        // +0x30: 0 no draw
};

/// The shapes' vertex arrays (offsets in VA = [[g_84ca9c38]]) and meshes (offsets in PS)
namespace CameraAlphaGeometry {
constexpr uint32_t kArrayBox = 0x1e8, kArrayCylinder = 0x5a8, kArray1 = 0x968, kArray2 = 0x3c8;
constexpr uint32_t kBoxTriangles = 0x760, kBoxLines = 0x7c8;                    // primitive_shapes.h's box
constexpr uint32_t kCylinderTriangles = 0x2490, kCylinderLines = 0x25c8;        // the cylinder's level 2
constexpr uint32_t kShape1Triangles = 0x1850, kShape1Lines = 0x18b8;            // U (which shape)
constexpr uint32_t kShape2Triangles = 0x2f40, kShape2Lines = 0x3078;            // U (which shape)
}  // namespace CameraAlphaGeometry

/// The meshes the items draw, by their PS offset
struct CameraAlphaShapes {
    CameraAlphaMesh box_triangles, box_lines;            // PS+0x760, PS+0x7c8
    CameraAlphaMesh cylinder_triangles, cylinder_lines;  // PS+0x2490, PS+0x25c8
    CameraAlphaMesh shape1_triangles, shape1_lines;      // PS+0x1850, PS+0x18b8
    CameraAlphaMesh shape2_triangles, shape2_lines;      // PS+0x2f40, PS+0x3078
};

/// The draw state's edits after f_802a2bf0's default: +4 = (+4 | w04_or) & w04_and, then the sets
struct CameraAlphaDrawState {
    bool set_h00 = false;
    uint16_t h00 = 0;            // +0x00 halfword (1 test only, 0x101 test and write, I)
    uint32_t w04_or = 0;         // +0x04
    uint32_t w04_and = ~0u;
    bool set_w1c = false;
    uint32_t w1c = 0;            // +0x1c: the colour write mask
    bool set_b65 = false;
    uint8_t b65 = 0;             // +0x65
};

struct CameraAlphaHooks {
    virtual ~CameraAlphaHooks() = default;
    virtual void bind_program(const OcclusionProgram& p) = 0;                    // shader_program_bind
    virtual void dispatch_compute() = 0;                                         // DispatchCompute(cmd, 1, 1, 1)
    /// dta_alloc; the colour block's +0x40 width, +0x42 height, +0x4a target (the depth's are not read)
    virtual OcclusionTargetFields alloc_target(const OcclusionTargetDesc& d) = 0;
    virtual void setup_colour_view() = 0;            // the colour view's vfunc +0x10 (0x8026fc30)
    virtual void setup_depth_view() = 0;             // the depth view's vfunc +0x10 (0x80264bb0)
    virtual void draw_state_default() = 0;           // f_802a2bf0
    virtual void draw_state_blend(const CameraAlphaDrawState& s) = 0;   // the edits on the default, draw_state_blend
    virtual void viewport_scissor(const OcclusionViewport& vp, const OcclusionTarget& t) = 0;
    virtual void rt_setup(const OcclusionTarget& t, const OcclusionViewport& vp, uint32_t w3, uint32_t w4,
                          const OcclusionClearValues& values) = 0;       // pass_rt_setup
    virtual void end_target() = 0;                   // the target's vfunc +0x28 (0x802801f0)
    virtual void barrier(uint32_t bits) = 0;         // nvnCommandBufferBarrier
    virtual void push_target(const char* name) = 0;  // f_802aa8f0(holder, target, name)
    virtual void set_render_targets() = 0;           // draw_set_render_targets(target, holder, 0, 0)
    virtual uint64_t colour_texture() = 0;           // the texture object over the colour block (sp+0x18)
    virtual void bind_texture(const OcclusionProgram& p, uint64_t texture) = 0;   // shader_program_texture_bind(p, holder, 0, texture)
    virtual void free_targets() = 0;                 // dta_free colour, then depth
    virtual void bind_vertex_array(uint32_t array) = 0;   // VA+array: its states +0x11c / +0x160, its buffers +0x108 / +0x110
    virtual void draw_mesh(uint32_t mesh, const CameraAlphaMesh& m) = 0;   // PS+mesh: DrawElements(cmd, primitive, type, count, address)
};

/// f_80291fc0's inputs outside X
struct CameraAlphaInput {
    const CameraAlphaRenderer* renderer = nullptr;
    const CameraAlphaShapes* shapes = nullptr;
    int32_t viewport_mode = 0;          // [[g_84cb4c38]]
    uint32_t barrier_flags = 0;         // w[[g_84ca2d60]+0x9cc]: bit 1 adds 0x100 to the barrier
};

/// f_80291fc0 0x80291fc0
void pass_camera_alpha(const CameraAlphaInput& in, const JobHolder& job, uint32_t view, CameraAlphaHooks& hooks);

/// f_80292ef0 0x80292ef0 (X, holder, v, a3): the depth items X+0x60
void camera_alpha_depth_draw(const CameraAlphaRenderer& x, const CameraAlphaShapes& shapes, const JobHolder& job,
                             uint32_t view, uint32_t a3, CameraAlphaHooks& hooks);

/// f_8043f6a0 0x8043f6a0 (X, holder, v, texture, a4): the colour items X+0x70 (texture 0: none bound)
void camera_alpha_colour_draw(const CameraAlphaRenderer& x, const CameraAlphaShapes& shapes, const JobHolder& job,
                              uint32_t view, uint64_t texture, uint32_t a4, CameraAlphaHooks& hooks);

/// f_8043f950 0x8043f950 (item, holder, location, a3)
void camera_alpha_item_draw(const CameraAlphaItem& item, const CameraAlphaShapes& shapes, const JobHolder& job,
                            uint32_t location, uint32_t a3, CameraAlphaHooks& hooks);

}  // namespace hr::port::render
