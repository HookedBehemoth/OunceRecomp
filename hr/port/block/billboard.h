// Verified against 0x814ffe20 .. 0x815001bc, 0x81501860 .. 0x81501924, 0x81501930 .. 0x815019f8, 0x81501bb0 .. 0x81501c50
//   by line on 2026-11-27: 2 deviations fixed, 4 listed (on the literal form, hr/port/shape_billboard_matrix.cpp; this
//   file is its readability pass, object code identical: work/handover/tools/port_neutral.py)
//   fixes: frecps_f32 / frsqrts_f32: the NaN rule of FPRecipStepFused / FPRSqrtStepFused (op1 negated, then
//     FPProcessNaNs(-a, b): signalling first, operand order) instead of whatever std::fma returns; frsqrts_f32: with
//     |a b| >= 2^128 (3 - a b overflowing while its half does not) (3 - a b) / 2 now rounds once, as the code does
//   checked bitwise against the A64 instructions (qemu-aarch64, FPCR = 0; work/re-scratch/p2/verify/rsqrte/):
//     frsqrte_f32 and frecpe_f32 over all 2^32 inputs, frecps_f32 / frsqrts_f32 over 2e8 pairs plus the ties
//   listed: (1) modes 3, 5, 6, 7 go to call_billboard_mode_function (not ported); (2) mode 1's table entry g_8489ab28
//     is 0 and mode 0 would index g_8489ab20 (the caller never passes 0): the port hands both to the integration;
//     (3) FPCR (FZ / DN) unknown, FPCR = 0 assumed; (4) fmul operand order differs in places (r * x in the cofactor
//     scale): NaN payload only
//
// Translation unit: 0x814ffe20..0x81501c50 (shape_billboard_matrix and, 11 functions on, the mode dispatch and the
// mode functions, adjacent: g_8489ab30 lists 0x81501930, 0x81501a00, 0x81501bb0, 0x815016c0, 0x81501c50, 0x81501db0).
// Likely original unit (I): the engine's billboard calculator of the skeleton (nn::g3d's billboard modes:
// world / world-viewpoint / Y-axis / screen ...).
//
// A billboard bone turns to face the view. With V the view matrix and W the bone's world matrix, M = V·W is the
// bone in view space; the bone's billboard mode rewrites M's rotation (keeping W's column lengths, the bone's scale),
// and the result is taken back to world space by V^-1 (and, for a parent bone, made relative by W^-1 so the child's
// own world can be multiplied on). Inverses are cofactor inverses with the engine's reciprocal estimate steps.
//
// Callers: shape_world_write_billboard 0x8009b8a0 (render/cull_cpu_shapes.h) at 0x8009b9e8 (the parent bone, a4 =
// 0) and 0x8009ba20 (a root bone, a4 = 1). Fields read (block/types.h): the skeleton's bones (+0x2e the mode, file
// U), bone records (+0x30 mode 4's direction, U) and world matrices (game logic); V from the caller (port).
// Constants: the tbl lane pairs g_83ca3040 / g_83ca3180 / g_83ca30f8 / g_83ca35d8, g_83e414a0 (0, 1, 0, 0),
// g_83e40ba0 (0, 0, 1, 0), the mode table g_8489ab30. U: FPCR as in a64.h; frsqrte follows ARMv8.0
// FPRSqrtEstimate (no FEAT_RPRES).
#pragma once

#include <cstdint>

#include "port/block/types.h"

namespace hr::port::block {

/// The billboard modes (Bone::flags & kBillboardModeMask) the port has; g_8489ab30[mode - 2] is the mode's function
namespace BillboardMode {
constexpr uint32_t kViewYAxis = 2;         // 0x81501930: the bone's Y axis in view space decides the turn
constexpr uint32_t kRecordDirection = 4;   // 0x81501bb0: the bone record's 2D direction decides it
}  // namespace BillboardMode

/// The integration: g_8489ab30[mode - 2] for modes 3 (0x81501a00, 106 insns), 5 (0x815016c0, 103), 6 (0x81501c50,
/// 85) and 7 (0x81501db0, 106): rewrites M (V·W) in place from V, W and the bone record R ([skel+0x18] + 0x60 i +
/// 0x20). Not yet ported.
void call_billboard_mode_function(uint32_t mode, Mat44& m, const Mat44& v, const Mat44& w, const BoneRecord& r);

/// shape_billboard_matrix 0x814ffe20 (skel, out, V, bone i, a4): out = V^-1 mode(V W), times W^-1 unless a4 bit 0
void shape_billboard_matrix(const Skeleton& skel, Mat44& out, const Mat44& v, int32_t i, uint32_t a4);

/// shape_billboard_mode_apply 0x81501860: the dispatch g_8489ab30[mode - 2](M, V, W, R), then M's columns times
/// |W.c_k| (the lengths taken before the mode)
void shape_billboard_mode_apply(uint32_t mode, Mat44& m, const Mat44& v, const Mat44& w, const BoneRecord& r);

/// f_81501930, BillboardMode::kViewYAxis: the bone's Y axis in view space, its xy normalised to n; M's rotation
/// becomes c0 = (n.y, -n.x, 0, 0), c1 = (n.x, n.y, 0, 0), c2 = (0, 0, 1, 0), c3 = (M.c3.xyz, 0)
void shape_billboard_mode2(Mat44& m, const Mat44& v, const Mat44& w);

/// f_81501bb0, BillboardMode::kRecordDirection: as mode 2 with n from the bone record's direction
void shape_billboard_mode4(Mat44& m, const BoneRecord& r);

/// frsqrte s (ARMv8.0 FPRSqrtEstimate, FPCR = 0)
float frsqrte_f32(float x);

}  // namespace hr::port::block
