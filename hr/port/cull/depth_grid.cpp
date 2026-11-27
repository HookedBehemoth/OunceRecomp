// The depth grid staging fill and its upload; the overview is in cull/depth_grid.h. Verified by line (see the header)
// and by tests/occluder_build.
#include "port/cull/depth_grid.h"

#include <cstring>

namespace hr::port::cull::grid {

// job_calc_runner 0x80099e58..0x8009a0ec (the unrolled-by-8 copy, its 32-bit destination index), 0x8009b1d4..
void depth_grid_stage(const GridOccluder& o, DepthGridStaging& staging) {
    if ((o.flags & 0x21u) != 1u) {
        // 0x8009b1d4: a 1 x 1 grid of the far depth
        const float far_z = o.current.far_z;   // [vd+0xa54]
        staging.width = 1;
        staging.height = 1;
        staging.inv_width = 1.0f;
        staging.inv_height = 1.0f;
        staging.cells[0] = far_z;
        return;
    }
    const int32_t w = o.current_proj.nx;   // [vd+0xbc8]
    const int32_t h = o.current_proj.ny;
    staging.width = w;
    staging.height = h;
    staging.inv_width = 1.0f / (float)w;
    staging.inv_height = 1.0f / (float)h;
    if (h < 1 || w < 1) return;
    const uint64_t row = (uint64_t)((uint32_t)w & 0x7fffffffu);   // x15
    const Cell* src = o.cells;                                    // [vd+0xc70]
    uint32_t dst = 0;                                             // w10 + w3
    for (uint64_t j = 0; j < (uint64_t)(uint32_t)h; ++j) {
        for (uint64_t i = 0; i < row; ++i) {
            const Cell& c = src[j * row + i];
            // tst flags, #3; csel the cell or [vd+0xa54] as the load's address
            const float* from = (c.flags & 3u) == 0 ? &c.depth : &o.current.far_z;
            std::memcpy(&staging.cells[(uint32_t)(dst + (uint32_t)i)], from, 4);
        }
        dst += (uint32_t)row;
    }
}

// depth_grid_camera_write 0x80365b70
void depth_grid_camera_write(DepthGridBlocks& dbx, const DepthGridStaging& staging) {
    DepthGridBlock& k = dbx.blocks[dbx.current];   // umaddl x22, w9, 0x90, x0; + 0x2bb0
    const uint64_t cur = k.current_cpu;            // x21, loaded before the calls
    grid_block_alignment(k.alignment_vfunc, k);
    grid_block_alignment(k.alignment_vfunc, k);
    if (k.reserve_vfunc != DepthGridBlock::kDefaultReserve) grid_block_reserve(k.reserve_vfunc, k, kReserveSize);
    // 0x80365be0
    const uint32_t member0 = k.layout->entries[0].offset;   // w[[[K+0x10]]+4]
    grid_memcpy_to_guest((uint64_t)member0 + (cur + kGridMemberOffset), &staging, sizeof staging);
    const uint8_t state = k.copy_state;     // w25
    const uint16_t stride = k.copy_stride;  // w23
    const uint32_t size = k.copy_size;      // w24
    const uint32_t a1 = grid_block_alignment(k.alignment_vfunc, k);   // w21
    const uint32_t a2 = grid_block_alignment(k.alignment_vfunc, k);   // w22
    const uint64_t pool = k.memory_pool;    // x20
    if (pool == 0) return;
    const uint32_t size2 = k.copy_size;     // w26
    const uint64_t offset = k.offset;       // x19
    if (!(grid_pool_get_flags(pool) & 4u)) return;
    const uint32_t aligned = (size + a1 - 1u) & (0u - a2);
    const uint64_t cs = (uint64_t)(uint32_t)(state >> 4) * stride;          // umull x8, w8, w23
    const uint64_t x8 = (uint64_t)(uint32_t)cs * aligned + offset;           // umaddl x8, w8, w9, x19
    const uint64_t start = x8 & ~0x3full;
    const uint64_t end = ((uint64_t)size2 + x8 + 0x3f) & ~0x3full;
    grid_pool_flush_mapped_range(pool, start, end - start);
}

}  // namespace hr::port::cull::grid
