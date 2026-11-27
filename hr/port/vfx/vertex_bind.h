// Verified against 0x802a0330..0x802a0384, 0x802a0390..0x802a03e8 by line on 2026-11-27: 0 deviations fixed
//   (differential test hr/port/tests/vfx_bind/: the image's code under unicorn, the NVN calls logged bitwise)
// The vertex input binds: span 0x802a0330..0x802a03e8 (gfx_bind_vertex_buffer f_802a0330, gfx_bind_vertex_state
// f_802a0390). Likely original unit: the engine's vertex buffer / vertex state wrappers (I).
//
// What they do (C): one vertex buffer range is bound at a stream index ([rec] the address through f_812c3500, the
// size argument); a vertex state object binds its attribute states (+0x08 count, +0x18 array) and then its stream
// states (+0x04 count, +0x10 array).
#pragma once

#include <cstdint>

#include "port/vfx/bind_hooks.h"
#include "port/vfx/bind_types.h"

namespace hr::port::vfx {

/// gfx_bind_vertex_buffer 0x802a0330 (cmd, index, &range, x3 unused, size): nvnCommandBufferBindVertexBuffer
void gfx_bind_vertex_buffer(VfxCmd8 cmd, int32_t index, const VfxBufferRange& range, uint64_t size,
                            VfxBindHooks& hooks);

/// gfx_bind_vertex_state 0x802a0390 (cmd, state): BindVertexAttribState, then BindVertexStreamState
void gfx_bind_vertex_state(VfxCmd8 cmd, const VfxVertexState& s, VfxBindHooks& hooks);

}  // namespace hr::port::vfx
