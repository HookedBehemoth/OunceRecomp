// Verified against 0x8124dcc0..0x8124dd80 by line on 2026-11-27: 0 deviations fixed; differential test tests/vfx_renderer_bind; the listed deviation kept (see the header)
// Sections (see view_block_upload.h for the unit):
//   f_8124dcc0 0x8124dcc0..0x8124dd80 (f_812bcfb0 the size getter, f_812bcfc0 / f_812bcfd0 the release / flush thunks)
#include "port/vfx/view_block_upload.h"

#include <cstdlib>
#include <cstring>

#include "port/vfx/agl_bind.h"
#include "port/vfx/gfx_bind.h"

namespace hr::port::vfx {

bool vfx_view_block_upload(VfxBufferRange& out, const VfxRingBuffer* buf, uint64_t* cursor, const void* src,
                           int32_t slot, uint64_t alignment) {
    const uint64_t offset = (alignment + *cursor - 1) & (0 - alignment);  // add, sub #1, and with neg x5
    const uint64_t end = offset + kViewBlockUploadSize;
    const uint64_t capacity = buf->size;                                   // f_812bcfb0: [buf+0x68]
    if (end > capacity) return false;                                      // b.hi; cset ls
    uint8_t* map = vbuf_dynamic_map(buf, slot);
    if (!map) std::abort();                                                // the engine copies to address `offset`
    std::memcpy(map + offset, src, kViewBlockUploadSize);
    // f_812bcfc0 -> f_812bcce0 -> f_80021a00: a bare ret
    vfx_ring_buffer_flush(buf);                                            // f_812bcfd0 -> f_812bcd00
    *cursor = end;
    out.address = buf->base + buf->stride * (uint64_t)(int64_t)slot + offset;   // madd (sxtw), add
    out.extra = buf->extra;
    return true;
}

}  // namespace hr::port::vfx
