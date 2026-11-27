// Verified against 0x81500200 .. 0x8150055c by line on 2026-11-27: 0 deviations fixed
//
// The skeleton's matrix palette block, 0x81500200..0x8150055c; the overview is in block/skeleton_palette_block.h.
// Exactness notes: each smooth lane is fmul(B, W), fmla, fmla (std::fma, the accumulator the addend), then
// fadd(t, chain) with t = 0 in lanes 0..2 (so -0 becomes +0) and the bone's translation in lane 3. The rigid rows
// are bit copies (zip / st2), kept as 32-bit integer moves so no float load can quiet a NaN.
#include "port/block/skeleton_palette_block.h"

#include <cmath>
#include <cstring>

#include "port/render/cull_cpu_shapes.h"   // nvn_buffer_map, nvn_buffer_flush_mapped_range (the integration)

namespace hr::port::block {

namespace {

// gfx_buffer_map 0x800a8df0 (out of line, bl at 0x8150022c): nvnBufferMap of the record's +0x08. The same small port
// as the one in render/cull_cpu_shapes.cpp (anonymous there).
uint8_t* gfx_buffer_map(const GfxBuffer& b) { return render::nvn_buffer_map(b.nvn_buffer); }

// gfx_buffer_flush_cached 0x800a9510 (out of line, bl at 0x81500540): nvnBufferFlushMappedRange only when the
// record's +0x01 has bit 1 (GfxBufferFlag::kCpuCached)
void gfx_buffer_flush_cached(const GfxBuffer& b, uint64_t offset, uint64_t size) {
    if (b.flags & GfxBufferFlag::kCpuCached) render::nvn_buffer_flush_mapped_range(b.nvn_buffer, offset, size);
}

/// The bone world of palette entry i: world + (sign-extended matrix_to_bone[i]) * 0x40 (ldrsh; add x, lsl #6). The
/// world pointer is re-read from skel+0x20 for every entry.
const Mat44& entry_world(const SkeletonPalette& skel, const int16_t* matrix_to_bone, uint64_t i) {
    return skel.world[(int64_t)matrix_to_bone[i]];
}

/// A smooth entry (0x815002a0..0x81500314 and 0x81500318..0x8150037c, the two halves of the paired loop, and the
/// odd tail 0x81500394..0x8150040c, all the same operations): row r lane k =
///   t + fma(B.r2[k], W.c2[r], fma(B.r1[k], W.c1[r], B.r0[k] * W.c0[r])),   t = (0, 0, 0, W.c3[r])[k]
/// i.e. rows 0..2 of W times the inverse model matrix B as a 4x4 affine. Stores: rows 0, 1 (stp), row 2 (str / stur).
void smooth_entry_write(uint8_t* out, const Mat44& w, const Mat34Rows& b) {
    float row[3][4];
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 4; k++) {
            float acc = b.r[0][k] * w.c[0][r];             // fmul v, v4, v0.s[r]
            acc = std::fma(b.r[1][k], w.c[1][r], acc);     // fmla v, v5, v1.s[r]
            acc = std::fma(b.r[2][k], w.c[2][r], acc);     // fmla v, v6, v2.s[r]
            const float t = k == 3 ? w.c[3][r] : 0.0f;     // movi #0; mov v.s[3], v3.s[r]
            row[r][k] = t + acc;                           // fadd v, t, acc
        }
    }
    std::memcpy(out + 0x00, row[0], 0x10);
    std::memcpy(out + 0x10, row[1], 0x10);
    std::memcpy(out + 0x20, row[2], 0x10);
}

/// The rows of the 4x4 column-major W as bits: row r = (W.c0[r], W.c1[r], W.c2[r], W.c3[r]) (the zips)
void world_rows_bits(const Mat44& w, uint32_t rows[3][4]) {
    uint32_t c[4][4];
    std::memcpy(c, w.c, sizeof c);
    for (int r = 0; r < 3; r++)
        for (int j = 0; j < 4; j++) rows[r][j] = c[j][r];
}

/// A rigid entry stored rows 0, 1, 2 (the odd head 0x81500440..0x8150047c: stp q3, q2; str q0; and the second of a
/// pair 0x815004e8..0x81500528: st2 row 0, str q0 row 1, st2 row 2)
void rigid_entry_write_in_order(uint8_t* out, const Mat44& w) {
    uint32_t rows[3][4];
    world_rows_bits(w, rows);
    std::memcpy(out + 0x00, rows[0], 0x10);
    std::memcpy(out + 0x10, rows[1], 0x10);
    std::memcpy(out + 0x20, rows[2], 0x10);
}

/// A rigid entry stored rows 0, 2, 1 (the first of a pair 0x815004a8..0x815004e4: st2 {v4, v5} row 0, st2 {v6, v7}
/// row 2, stur q0 row 1)
void rigid_entry_write_row2_first(uint8_t* out, const Mat44& w) {
    uint32_t rows[3][4];
    world_rows_bits(w, rows);
    std::memcpy(out + 0x00, rows[0], 0x10);
    std::memcpy(out + 0x20, rows[2], 0x10);
    std::memcpy(out + 0x10, rows[1], 0x10);
}

}  // namespace

// ---- ubo_shape_block_write 0x81500200..0x8150055c ------------------------------------------------------------------

void skeleton_palette_block_write(const SkeletonPalette& skel, uint32_t copy) {
    if (skel.block_size == 0) return;                                        // ldr x8, [x0, #0x40]; cbz  0x81500204
    const int32_t c = (int32_t)copy;                                         // w20 (smaddl / sxtw: signed)
    uint8_t* dst = gfx_buffer_map(skel.buffers[c]);                          // smaddl x0, w1, #0x48, x8  0x8150022c

    // 0x81500230..0x8150023c: the resource, its index table (kept in x8) and the smooth count (kept in w9)
    const ResSkeleton* res = skel.res;
    const int16_t* matrix_to_bone = res->matrix_to_bone;
    const uint32_t smooth = res->smooth_count;
    uint32_t end;   // w13: smooth + rigid
    if (smooth == 0) {
        // B6 0x8150025c..0x81500270: the smooth count is the constant 0, the rigid count from the same res
        end = 0u + res->rigid_count;
    } else {
        // 0x81500240..0x8150040c: the smooth entries: pairs (0x815002a0..0x81500388), then the odd one (B11)
        const Mat34Rows* inverse_model = res->inverse_model;                 // ldr x10, [x11, #0x20]
        for (uint64_t i = 0; i < smooth; i++)
            smooth_entry_write(dst + kPaletteEntryBytes * i, entry_world(skel, matrix_to_bone, i), inverse_model[i]);
        // B12 0x81500410..0x81500420: both counts re-read from [skel+0]
        end = (uint32_t)skel.res->smooth_count + (uint32_t)skel.res->rigid_count;
    }

    // 0x8150042c..0x8150052c: the rigid entries [smooth, end) (cmp w13, w9; b.hi / b.ls: unsigned), the odd one first
    if (end > smooth) {
        uint64_t i = smooth;                                                 // x9
        if ((end - smooth) & 1) {                                            // tbz w15, #0  0x8150043c
            rigid_entry_write_in_order(dst + (uint64_t)(uint32_t)i * kPaletteEntryBytes,   // umaddl w9, #0x30
                                       entry_world(skel, matrix_to_bone, i));
            i++;
        }
        for (; i != end; i += 2) {                                           // subs x11, #2; b.ne  0x8150052c
            uint8_t* out = dst + (uint64_t)(uint32_t)i * kPaletteEntryBytes;
            rigid_entry_write_row2_first(out, entry_world(skel, matrix_to_bone, i));
            rigid_entry_write_in_order(out + kPaletteEntryBytes, entry_world(skel, matrix_to_bone, i + 1));
        }
    }

    // B18 0x81500530..0x81500558: the flush of the whole block (record and size re-read), then the release
    gfx_buffer_flush_cached(skel.buffers[c], 0, skel.block_size);           // x1 = 0, x2 = [skel+0x40]  0x81500540
    // b f_80021a00 (0x81500558): a bare ret
}

}  // namespace hr::port::block
