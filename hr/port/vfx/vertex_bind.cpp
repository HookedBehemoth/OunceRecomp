// Verified against 0x802a0330..0x802a0384, 0x802a0390..0x802a03e8 by line on 2026-11-27: 0 deviations fixed
//   (differential test hr/port/tests/vfx_bind/: the image's code under unicorn, the NVN calls logged bitwise)
// Sections (see vertex_bind.h for the unit):
//   gfx_bind_vertex_buffer (f_802a0330) 0x802a0330..0x802a0384
//   gfx_bind_vertex_state (f_802a0390) 0x802a0390..0x802a03e8
#include "port/vfx/vertex_bind.h"

namespace hr::port::vfx {

void gfx_bind_vertex_buffer(VfxCmd8 cmd, int32_t index, const VfxBufferRange& range, uint64_t size,
                            VfxBindHooks& hooks) {
    hooks.nvn_bind_vertex_buffer(cmd, index, range.address, size);         // f_812c3500: the address unchanged
}

void gfx_bind_vertex_state(VfxCmd8 cmd, const VfxVertexState& s, VfxBindHooks& hooks) {
    hooks.nvn_bind_vertex_attrib_state(cmd, s.attrib_count, s.attribs);    // w1 [x1+8], x2 [x1+0x18]
    hooks.nvn_bind_vertex_stream_state(cmd, s.stream_count, s.streams);    // w1 [x1+4], x2 [x1+0x10]
}

}  // namespace hr::port::vfx
