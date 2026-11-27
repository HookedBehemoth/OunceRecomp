// UNVERIFIED
// The c13 view block's upload into the per-core ring buffer: span 0x8124dcc0..0x8124dd80 (f_8124dcc0, one function;
// its one caller is vfx_view_block_bind 0x81256a40). Likely original unit: the Vfx3 system's per-core temporary buffer
// (nn::vfx3 TemporaryBuffer's Alloc + copy) (I).
//
// What it does (C): the core's cursor ([ri+0xb8]) is rounded up to the resource's alignment; when the 0x210-byte copy
// fits under the buffer's per-copy size (+0x68), the view block is copied there through the CPU map of the core's
// copy (+0x08 stride by the slot ri+0xc0), the map released (a bare ret) and flushed, the cursor advanced, and the
// GPU range {base + stride * slot + offset, +0x18} returned. Returns whether it fitted; nothing changes when not.
#pragma once

#include <cstdint>

#include "port/vfx/bind_types.h"

namespace hr::port::vfx {

/// The bytes the view block copy takes (memcpy 0x210 and the cursor step)
constexpr uint64_t kViewBlockUploadSize = 0x210;

/// f_8124dcc0 (&range out, buf, &cursor, src, slot, alignment); src must hold kViewBlockUploadSize bytes
bool vfx_view_block_upload(VfxBufferRange& out, const VfxRingBuffer* buf, uint64_t* cursor, const void* src,
                           int32_t slot, uint64_t alignment);

}  // namespace hr::port::vfx
