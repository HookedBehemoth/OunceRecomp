// Verified against job_calc_runner 0x80099e58..0x8009a0f0 with 0x8009b1cc..0x8009b1f0 and depth_grid_camera_write
// 0x80365b70..0x80365ce4 by line on 2026-11-27: 0 deviations fixed. Also tested by hr/port/tests/occluder_build (the
// engine emulated, every block reached)
//
// Ports:
//   job_calc_runner 0x80099e58..0x8009a0ec with 0x8009b1cc..0x8009b1f0 (the depth grid staging fill; one segment of
//     the function)
//   depth_grid_camera_write 0x80365b70 (93 instructions)
// Translation units: job_calc_runner's segment stands alone; depth_grid_camera_write is agl::utl::DepthBufferEx's (I)
// (report_reader_a 0x80365f00, its neighbour, stays a hook: it hands over the read-back grid, cull/occluder_build.h
// GridDepthBuffer).
//
// The occluder's cells as a float grid for the shaders, per view (job_calc_runner, after cull_grid_occluder):
//   staging = vd + 0xd40 (DepthGridStaging): with (O.flags & 0x21) == 1, W, H = the occluder's (O+0x5c0), 1 / W,
//   1 / H, and cell idx = j * W + i the cell's depth, or the current far depth (O+0x44c) where the cell's flags bits
//   0..1 are set; otherwise a 1 x 1 grid of the far depth. Then depth_grid_camera_write(DBX, staging): the 0x2420
//   bytes into the depth buffer's current uniform block at member 0's offset + 0x1550, and the block's copy flushed
//   when its pool is CPU cached. job_calc_runner also stores staging's address in camera records 0..2 (VR+0x2e0,
//   with O at VR+0x2d0): ubo_view_camera_write's m23 copy (view/view_camera_m23.h) reads it.
#pragma once

#include <cstddef>
#include <cstdint>

#include "port/cull/occluder_build.h"
#include "port/view/types.h"

namespace hr::port::cull::grid {

/// The staging grid vd + 0xd40 (0x2420 bytes; the c3 member m23's layout). Layout exact.
struct DepthGridStaging {
    int32_t width = 0;          // +0x00
    int32_t height = 0;         // +0x04
    float inv_width = 0;        // +0x08
    float inv_height = 0;       // +0x0c
    uint8_t pad_10[0x10] = {};  // +0x10: not written by the fill
    float cells[0x900] = {};    // +0x20: width * height depths, row-major. U: the fill has no bound (the engine
                                //   writes past +0x2420 into vd + 0x3180.. when W * H > 0x900); O+0x5c0's writer is
                                //   not read, so W * H <= 0x900 is an assumption the integration must check
};
static_assert(offsetof(DepthGridStaging, cells) == 0x20);
static_assert(sizeof(DepthGridStaging) == 0x2420);

/// job_calc_runner 0x80099e58..0x8009a0ec, 0x8009b1d4..0x8009b1f0: staging from the occluder
void depth_grid_stage(const GridOccluder& o, DepthGridStaging& staging);

/// An agl::UniformBlock of the depth buffer (0x90 apart from DBX+0x2bb0): view::ViewBlock's fields plus the pool and
/// the second virtual slot. Owner: the engine.
struct DepthGridBlock {
    uint64_t alignment_vfunc = 0x8002a580u;   // [K+0]+0x28 (the guest function's address)
    uint64_t reserve_vfunc = kDefaultReserve;  // [K+0]+0x40
    const view::MemberLayout* layout = nullptr;  // +0x10
    uint64_t current_cpu = 0;                 // +0x18: the current copy's CPU address
    uint64_t offset = 0;                      // +0x20
    uint64_t memory_pool = 0;                 // +0x30: the NVN memory pool (0: no flush)
    uint32_t copy_size = 0;                   // +0x40
    uint16_t copy_stride = 0;                 // +0x48
    uint8_t copy_state = 0;                   // +0x4a: high nibble the current copy

    /// [g_84cb4fb0] = 0x834bc140: the +0x40 slot's default (not called)
    static constexpr uint64_t kDefaultReserve = 0x834bc140u;
};

/// The depth buffer's block array: K = DBX + 0x2bb0 + 0x90 * b[DBX+0x13]
struct DepthGridBlocks {
    uint8_t current = 0;               // +0x13
    DepthGridBlock* blocks = nullptr;  // &DBX+0x2bb0 (0x90 apart in the engine; consecutive here)
};

/// The byte offset of the grid in the block's member 0 (the shaders' grid programs overwrite +0x20..+0x920 of it)
inline constexpr uint32_t kGridMemberOffset = 0x1550;
/// The +0x40 slot's argument
inline constexpr uint32_t kReserveSize = 0x3970;

// ---- the integration (hooks) ----------------------------------------------------------------------------------------

/// [K+0]+0x28 called as fn(K): the alignment (w0); called unconditionally here (four times)
uint32_t grid_block_alignment(uint64_t fn, DepthGridBlock& k);
/// [K+0]+0x40 called as fn(K, 0x3970) when it is not the default
void grid_block_reserve(uint64_t fn, DepthGridBlock& k, uint32_t size);
/// libc_memcpy(dst, src, n) into guest memory
void grid_memcpy_to_guest(uint64_t dst, const void* src, uint64_t n);
/// [g_84cad820] (pool) -> flags (I: nvnMemoryPoolGetFlags)
uint32_t grid_pool_get_flags(uint64_t pool);
/// [g_84d67390] (pool, offset, size), tail-called (I: nvnMemoryPoolFlushMappedRange)
void grid_pool_flush_mapped_range(uint64_t pool, uint64_t offset, uint64_t size);

/// depth_grid_camera_write 0x80365b70 (x0 = DBX, x1 = staging)
void depth_grid_camera_write(DepthGridBlocks& dbx, const DepthGridStaging& staging);

}  // namespace hr::port::cull::grid
