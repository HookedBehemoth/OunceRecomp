// Verified against 0x81500200 .. 0x8150055c by line on 2026-11-27: 0 deviations fixed
//
// Translation unit: 0x81500200..0x8150055c, one function (ubo_shape_block_write in games/oot/labels.txt). It lies
// inside block/billboard's span 0x814ffe20..0x81501c50: shape_billboard_matrix 0x814ffe20, then f_815001c0 (the
// skeleton world calculator's dispatch over the table g_8489aad0), then this function, then the table's world
// calculators 0x81500560.. and the billboard modes. So it would merge into hr/port/block/billboard.{h,cpp} at its
// address position (between shape_billboard_matrix and shape_billboard_mode_apply). Likely original unit (I): the
// engine's skeleton object (nn::g3d SkeletonObj: world calculation, billboards, the matrix palette block).
//
// The skeleton's matrix palette block (the per-skeleton uniform block of skin matrices) for one ring copy: entry i
// (0x30 bytes, a 3x4 row-major matrix at +0x30 i) is, for the smooth (skinned) entries i < smooth_count, the bone
// world W[matrix_to_bone[i]] times the inverse model (inverse bind) matrix i; for the rigid entries smooth_count <=
// i < smooth_count + rigid_count, the bone world W[matrix_to_bone[i]] itself (rows 0..2 of the 4x4 column-major
// matrix). The copy's buffer is mapped, written whole, flushed when CPU cached, then released (a bare ret).
//
// Callers (C): only through f_8002a5a0 (x0 = [x0+0x20], tail call: the ShapeModel's skeleton, unit + 0xd8 + 0x20),
// which is called by the model unit's default block update f_835b9b00 (vtable +0x320, the slot g_84ca3160) and by
// its two inlined copies, cull_cpu_shapes 0x800a1d14..0x800a1d54 and f_835b8550 0x835b8604..0x835b8644: when the
// unit's +0x2fc has none of bits 9, 11, 12 (& 0x1a00), copy = unit+0x14 & 3 (the current ring copy), then
// shape_world_write_units with the same copy. So it runs once per unit per frame in the CPU cull pass, before the c4
// world rows.
//
// Inputs (C for the offsets read here): ResSkeleton (file: the bfres FSKL, hr/bfres.cpp reads the same +0x18 / +0x20
// / +0x3a / +0x3c); the bone world matrices (game logic: the skeleton pass, from captures); the buffer records and
// block size (engine: model setup). U: whether the block size is exactly 0x30 (smooth + rigid) or padded.
//
// Where hr differs (I, from hr/skeleton.cpp skeleton_palette): hr's lanes 0..2 of a smooth row are the fma chain
// alone; the engine adds +0.0 to them (fadd of a zero vector), so a -0.0 chain result is +0.0 in the game's bytes.
// hr's fmul operand order is W * B (the engine B * W): NaN payload only.
#pragma once

#include <cstdint>

#include "port/block/types.h"

namespace hr::port::block {

/// One inverse model (inverse bind) matrix of the file: 3 rows of 4 floats (0x30 bytes, row-major, t in lane 3)
struct Mat34Rows {
    float r[3][4] = {};
};

/// The skeleton resource (bfres FSKL, [skel+0]). Owner: file
struct ResSkeleton {
    const int16_t* matrix_to_bone = nullptr;    // +0x18: smooth_count + rigid_count bone indices (ldrsh: signed)
    const Mat34Rows* inverse_model = nullptr;   // +0x20: one per smooth entry
    uint16_t bone_count = 0;                    // +0x38 (not read here)
    uint16_t smooth_count = 0;                  // +0x3a
    uint16_t rigid_count = 0;                   // +0x3c
};

/// The skeleton object as this writer reads it: the same engine object as block::Skeleton (its +0x20 world is that
/// struct's field); kept apart only because block/types.h is not this file's. The final pass merges the two.
struct SkeletonPalette {
    const ResSkeleton* res = nullptr;   // +0x00 (file)
    const Mat44* world = nullptr;       // +0x20: the bone world matrices, 0x40 each (game logic: the skeleton pass)
    const GfxBuffer* buffers = nullptr; // +0x38: one buffer record per ring copy (0x48 each in the engine; engine)
    uint64_t block_size = 0;            // +0x40: 0: no palette block (nothing written); else the flush size (engine)
};

/// One palette entry's bytes
constexpr uint32_t kPaletteEntryBytes = 0x30;

/// ubo_shape_block_write 0x81500200 (skeleton, copy): the matrix palette block of ring copy `copy` (signed: sxtw)
void skeleton_palette_block_write(const SkeletonPalette& skel, uint32_t copy);

}  // namespace hr::port::block
