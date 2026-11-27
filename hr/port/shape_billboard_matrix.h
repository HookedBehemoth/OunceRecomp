// Verified against 0x814ffe20 .. 0x815001bc, 0x81501860 .. 0x81501924, 0x81501930 .. 0x815019f8, 0x81501bb0 .. 0x81501c50 by line on 2026-11-27: 2 deviations fixed, 4 listed
//   fixes: frecps_f32 / frsqrts_f32: the NaN rule of FPRecipStepFused / FPRSqrtStepFused (op1 negated, then
//     FPProcessNaNs(-a, b): signalling first, operand order) instead of whatever std::fma returns; frsqrts_f32: with
//     |a b| >= 2^128 (3 - a b overflowing while its half does not) (3 - a b) / 2 now rounds once, as the code does
//   checked bitwise against the A64 instructions (qemu-aarch64, FPCR = 0; work/re-scratch/p2/verify/rsqrte/):
//     frsqrte_f32 and frecpe_f32 over all 2^32 inputs, frecps_f32 / frsqrts_f32 over 2e8 pairs plus the ties
//   listed: (1) modes 3, 5, 6, 7 are hook_billboard_mode (not ported); (2) mode 1's table entry g_8489ab28 is 0 and
//     mode 0 would index g_8489ab20 (the caller never passes 0): the port hands both to the hook; (3) FPCR (FZ / DN)
//     unknown, FPCR = 0 assumed; (4) fmul operand order differs in places (r * x in the cofactor scale): NaN payload only
// The billboard bone matrix: f_814ffe20 0x814ffe20..0x815001bc (231 instructions), its mode dispatch f_81501860
// 0x81501860..0x81501924 (49), and the two mode functions read so far: mode 2 f_81501930 0x81501930..0x815019f8 (50)
// and mode 4 f_81501bb0 0x81501bb0..0x81501c50 (40). Modes 3, 5, 6, 7 are hooks (see below).
//
// Callers: f_8009b8a0 (shape_world_write_billboard, hr/port/shape_block.cpp) at 0x8009b9e8 (the parent bone, a4 = 0)
// and 0x8009ba20 (a root bone, a4 = 1).
//
// What it computes (C, from the asm): with V the view matrix (a2, 4x4 column-major) and W the bone's world matrix
// ([skel+0x20] + 0x40 i):
//   M = V·W (column j = V.c0 W[j].x + V.c1 W[j].y + V.c2 W[j].z (+ V.c3 for j = 3); fmul, fmla, fmla, fadd)  0x814ffe88
//   f_81501860(mode = h[[skel+0x10] + 0x58 i + 0x2e] & 7, M, V, W, R = [skel+0x18] + 0x60 i + 0x20):
//     L_k = |W.c_k| over all 4 lanes (k = 0..2), the mode's function g_8489ab30[mode - 2](M, V, W, R) rewrites M,
//     then M.c_k *= L_k                                                                                    0x81501874
//   out = V^-1 · M, V^-1 the cofactor inverse of V's 3x3 (det by tbl shuffles, 1/det by frecpe + 2 frecps steps,
//     all four columns zeroed when det == 0) with column 3 = -(X t.x) - Y t.y - Z t.z                       0x814ffecc
//   a4 bit 0 clear: out = out · W^-1 (the same inverse of W)                                                  0x81500050
//
// Fields read (offset, owner):
//   skel+0x10 q bones (0x58 each): +0x2e h (bits 0..2 the billboard mode)               file (the model's bones) U
//   skel+0x18 q bone records (0x60 each): +0x30 f[2] (mode 4: R+0x10)                     U (game logic / skeleton)
//   skel+0x20 q bone world matrices (0x40 each, 4x4 column-major)                         game logic (skeleton pass)
//   a2: the view matrix (4x4 column-major, 0x40)                                          port (f_8009b8a0's caller)
//   g_83ca3040 / g_83ca3180 / g_83ca30f8 / g_83ca35d8: the tbl lane pairs (1,2) (0,3) (2,0) (1,3)      constant
//   g_83e414a0 (0, 1, 0, 0), g_83e40ba0 (0, 0, 1, 0)                                                  constant
//   g_8489ab30[6]: 0x81501930 0x81501a00 0x81501bb0 0x815016c0 0x81501c50 0x81501db0 (modes 2..7); mode 1 indexes
//   g_8489ab28 = 0 (U: never reached)                                                                  constant
//
// U: FPCR (flush-to-zero / default-NaN) as in a64.h; frsqrte follows ARMv8.0 FPRSqrtEstimate (no FEAT_RPRES).
#pragma once

#include <cstdint>

namespace hr::port {

/// A 4x4 column-major matrix as the engine keeps it (c[col][lane])
struct ShpMat44 {
    float c[4][4] = {};
};

/// A bone (0x58 bytes, [skel+0x10] + 0x58 i)
struct ShpBone {
    uint16_t h28_parent = 0xffff;   // +0x28 the parent bone (0xffff: none)                              file U
    uint16_t h2e_flags = 0;         // +0x2e bits 0..2: the billboard mode                               file U
};

/// A bone record (0x60 bytes, [skel+0x18] + 0x60 i); the mode functions get its +0x20
struct ShpBoneRec {
    float f30[2] = {};              // +0x30 (R+0x10): mode 4's 2D direction                             U
};

/// The skeleton ([model+0x20] of f_8009b8a0's x0)
struct ShpSkeleton {
    const ShpBone* q10_bones = nullptr;      // +0x10
    const ShpBoneRec* q18_recs = nullptr;    // +0x18
    const ShpMat44* q20_world = nullptr;     // +0x20 the bone world matrices                            game logic
};

/// HOOK g_8489ab30[mode - 2] for modes 3 (0x81501a00, 106 insns), 5 (0x815016c0, 103), 6 (0x81501c50, 85) and 7
/// (0x81501db0, 106): rewrites M (V·W) in place from V, W and the bone record R ([skel+0x18] + 0x60 i + 0x20).
/// Not yet ported.
void hook_billboard_mode(uint32_t mode, ShpMat44& m, const ShpMat44& v, const ShpMat44& w, const ShpBoneRec& r);

/// f_81501930, mode 2: the bone's Y axis in view space, its xy normalised to n; M's rotation becomes
/// c0 = (n.y, -n.x, 0, 0), c1 = (n.x, n.y, 0, 0), c2 = (0, 0, 1, 0), c3 = (M.c3.xyz, 0)
void billboard_mode2(ShpMat44& m, const ShpMat44& v, const ShpMat44& w);

/// f_81501bb0, mode 4: as mode 2 with n from the bone record's 2D vector R+0x10
void billboard_mode4(ShpMat44& m, const ShpBoneRec& r);

/// f_81501860: the dispatch with W's column lengths
void billboard_mode_apply(uint32_t mode, ShpMat44& m, const ShpMat44& v, const ShpMat44& w, const ShpBoneRec& r);

/// f_814ffe20(skel, out, V, i, a4)
void billboard_matrix(const ShpSkeleton& skel, ShpMat44& out, const ShpMat44& v, int32_t i, uint32_t a4);

/// frsqrte s (ARMv8.0 FPRSqrtEstimate, FPCR = 0)
float frsqrte_f32(float x);

}  // namespace hr::port
