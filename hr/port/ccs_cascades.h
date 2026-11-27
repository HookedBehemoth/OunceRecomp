// Verified against 0x8009f9f8 .. 0x8009fdf8, 0x800a1e9c .. 0x800a2008, 0x800a2754 .. 0x800a2768, 0x800a2c84 .. 0x800a2c90, 0x800a34cc .. 0x800a34e0, 0x800a37b0 .. 0x800a382c, 0x800a38dc .. 0x800a3950, 0x800a398c .. 0x800a3ad0 by line on 2026-11-27: 1 deviation fixed (ccs_cube_cull: w18 = 0 reported on the sphere path's empty mask)
// cull_cpu_shapes 0x8009bb80, region E1: after the views, the model's env cube faces' cull. Decompile lines
// 4976..5327 of work/re-scratch/p2/dec_ccs2.c; the blocks (C, from work/re-scratch/p2/ccs.s):
//   0x8009f9f8..0x8009fa0c   w[model+0xc] = the views' result (w27), the gate's first test, the fail value w22 = 0
//   0x8009fb3c..0x8009fdf8   the gate's other tests, the vfunc +0x258 test, the inline model_cube_cull: the sphere
//                            loop and the shapes' records (cull_cube_record_add inlined at 0x8009fd04..0x8009fde0)
//   0x800a1e9c..0x800a2008   the instance set's gate and AABB loop (camera_aabb_test inlined at 0x800a1efc..0x800a1fe4)
//   0x800a2754..0x800a2768   the gate 0x8366cb30 (returns 0, inlined)
//   0x800a2c84..0x800a2c90   F bit 3 clear: every face
//   0x800a34cc..0x800a34e0   no faces / no shapes
//   0x800a37b0..0x800a382c   the shape getter and the shape key vfuncs, called
//   0x800a38dc..0x800a38f8   vfunc +0x258 not the default: called with (model, set, F bit 3)
//   0x800a38fc..0x800a3950   the sphere query (kind 2)
//   0x800a398c..0x800a3aa8   the instance set's gate, called; the box query (kind 3) and f_8356d390 calls
//   0x800a3ac4..0x800a3ad0   the non-instance gate, called
// It joins 0x8009fa10 (region E2) with w22 the result.
//
// Entered from 0x8009c128 (after a called view entry, x20 = [sp+0x148]) and by falling through 0x8009f9f4 (the inlined
// entries' end, which first stores q[sp+0x188 + 0x38·w[sp+0x160]] = 0; that store belongs to regions B..D, not here).
//
// What the code is (C unless marked): a model with [[model+0x38]+0x24] bit 5, while the env cube capture manager
// [ctx+0x30f0] exists and b[[ctx+0x2f08]+0x540] == 1 (the gate pass_env_cube_capture_gate 0x80288be0 tests the same
// two), is culled against the manager's face cameras ([mgr+0xf20 + 8k], k < w[mgr+0xf18]) by the model's vfunc
// +0x258, inlined when it is model_cube_cull 0x8366c1d0. The inline copy matches 0x8366c1d0 block for block (checked
// instruction by instruction) except that it devirtualizes: the gate [[model+0x90]+0x10] is 1 when it is g_84cb5d20
// and, on the sphere path only, 0 when it is 0x8366cb30; the shape getter vfunc +0x1f0 is [[model+0x158] +
// 8·index] when it is g_84ca3100; the shape key vfunc +0x60 (already devirtualized inside 0x8360aa50). These are
// not the sun cascades (the brief's name): the sun cascades' model bits come from the view loop (0x800a4e44..,
// docs/graphics/shadows.md "The model's cascade bits"), not from here.
//
// Fields read (offset, owner):
//   model+0 vtable (+0x1f0, +0x258), h+0x12 bits 2, 3, b+0x17, h+0x24, +0x30, +0x38 (+8, w+0x18, b+0x24 bit 5), +0x48 X,
//   +0x60 the sphere, +0x90 the query object (vtable +0, +0x10), +0x158 the shapes     port (the model)
//   X+0x74..+0x88                                                                      port (the instance set)
//   [ctx+0x30f0] the cube manager: +0xf18 count, +0xf1c LOD limit, +0xf20 cameras, +0x1120 counter, +0x1128 buffer,
//   +0x1130 / +0x1138 lists                                                            game logic (the cube capture)
//   b[[ctx+0x2f08]+0x540]                                                              game logic (U: the writer)
//   the face camera: +0x08, +0x108, +0x1c8, +0x1cc, +0x1f0..+0x267                     game logic (U: the writer)
//   shape +0, +0x08, h+0x1a, h+0x1e, b+0x20, h+0x22, [+0x68]+0x1f8                       port (the shapes)
//   [sp+0xb8] = F & 8 (w15 at 0x8009bd44, stored at 0x8009bd8c; F = w1 & h[model+0x10])  region A
//   g_84ca3100, g_84cb5d20, g_84cb5d88                                                  system (code addresses)
// Written: w[model+0xc], [[model+0x38]+0x18] bits 5, 6, the records, the lists, the counters.
//
// Hooks: hook_ccs_model_cube_cull (vfunc +0x258), hook_cull_sphere_gate, hook_ccs_cube_query, hook_ccs_model_shape,
// hook_ccs_shape_key (hr/port/ccs_cube_types.h).
//
// Where hr/renderer.cpp's hand cube cull ("the cube cull (cull_cpu_shapes 0x8009fb3c..0x8009fc74)", ~line 3985)
// differs from this code:
//   - its sphere is the model's drawn box through the instance's world matrix (centre, half diagonal; I there), not
//     [model+0x60]; it has no instance-set AABB path (X+0x74.. against the camera's world box +0x250 and planes +0x1f0);
//   - its view-space position and the four planes are rebuilt from cube_face_camera (normalized basis, analytic
//     (max(|x|, |y|) - t·depth) / sqrt(1 + t²)), not c+0x108 / c+0x08 with the code's fma order; its near / far /
//     plane compares match the code's (> , <, >= r) for ordered values;
//   - it culls a draw per face (cube_faces >> face); the code keeps the model when any face passes and writes one
//     record per casting shape (material b+0 & 0xc) with the face mask, into list (nibble & 6) != 0;
//   - no gate ([[model+0x38]+0x24] bit 5, b540), no F bit 3 (clear: every face of the count, no test), no query
//     hooks, no record capacity, no LOD limit (record h0e bits 6..9 = min(w[mgr+0xf1c], b[model+0x17] - 1)).
// hr/shadows.cpp does not compute anything from this region.
//
// What region E2 (0x8009fa10..) receives: w22 = the result (0 / 1, or vfunc +0x258's w0; tbnz w22, #0 at 0x8009fa2c
// takes 0x800a1c60), w18 = the face mask (0 on the empty-mask exits 0x8009fc74 / 0x800a2004; left as it was on the vfunc
// path and the gate fails before 0x8009fbc8; whether E2 reads it before writing it is not traced here, U), x9 = [sp+0xe8] (A: [model+0x50] from 0x8009bc7c), w[model+0xc];
// x20 is no longer the context (E2 reloads [sp+0x148]).
#pragma once

#include <cstdint>

#include "port/ccs_cube_types.h"

namespace hr::port {

struct CcsCubeResult {
    uint32_t w22 = 0;          // the result E2 tests (bit 0)
    uint32_t w18 = 0;          // the face mask when this region set it
    bool w18_set = false;      // false: w18 is the register's prior value (the vfunc / gate-fail paths)
};

/// Region E1. views_result: w27 (the views' result); f8: [sp+0xb8] = F & 8
CcsCubeResult ccs_cube_cull(CcsModel& model, uint32_t views_result, const CcsCtx& ctx, uint32_t f8,
                            const CcsCubeGlobals& g);

}  // namespace hr::port
