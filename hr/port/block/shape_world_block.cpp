// One unit shape's c4 block copy (shape_world_block_write 0x814e86b0); the overview is in block/shape_world_block.h.
#include "port/block/shape_world_block.h"

#include <cstring>

namespace hr::port::block {

// 0x814e86b0..0x814e8794
void shape_world_block_write(ShapeItem& item, uint32_t view, const Mat44& m, uint32_t copy) {
    if (item.enabled == 0) return;                                                         // 0x814e86b4
    // 0x814e86d8..0x814e8714: the slot (none without slots)
    ShapeSlot* rec = nullptr;
    if ((uint8_t)item.flags & ShapeItemFlag::kHasSlots) {                                  // ldrb +8
        int32_t idx;
        if (item.per_view) idx = (int32_t)(view * item.view_stride + copy);                // madd w
        else idx = (int32_t)copy;
        rec = item.slots == nullptr ? nullptr : shape_slot(item, idx);                     // csel 0x814e8714
    }
    uint8_t* blk = map_shape_slot(rec);                                                    // gfx_buffer_map
    // 0x814e8728..0x814e8758: the rows of the 4x4 column-major matrix, row r = (c0[r], c1[r], c2[r], c3[r]) (zip)
    const uint32_t word_30 = item.res->block_word_30;                                      // 0x814e873c
    std::memcpy(blk + 0x30, &word_30, 4);
    float rows[12];
    for (int r = 0; r < 3; r++)
        for (int j = 0; j < 4; j++) rows[4 * r + j] = m.c[j][r];
    std::memcpy(blk + 0x00, rows, 0x30);                                                   // stp q3, q2; str q0
    // 0x814e875c: +0x40, the staging (the world offset), size sbfx([+0x58], 0, 34) & ~3
    const int64_t sz = (int64_t)(item.staging_size << 30) >> 30;
    std::memcpy(blk + 0x40, item.staging, (size_t)((uint64_t)sz & ~3ull));
    flush_shape_slot(rec, 0, 0x100);                                                       // gfx_buffer_flush_cached
    release_shape_slot(rec);                                                               // f_80021a00
}

}  // namespace hr::port::block
