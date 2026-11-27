// Verified against 0x835b2190 .. 0x835b21e8 by line on 2026-11-27: 0 deviations fixed (on the literal form,
//   hr/port/cull_visible.{h,cpp} (instance_lod_nibble_store); this file is its readability pass, object code
//   identical: work/handover/tools/port_neutral.py)
//
// Translation unit: 0x835b2190..0x835b21e8, one function with no ported neighbour (the next, draw_run_list_bound
// 0x835b4c50, lies 68 functions away). Likely original unit (I): the instance set's per-view LOD storage.
//
// cull_instance_lod_nibble_store(I, lod, view): the per-view instance culls' last step for a visible instance (126 call
// sites, cull_instances_view 0x8363c470 at 0x8363c824). It writes the view's LOD into the instance's LOD nibbles,
// double-buffered by the frame parity, and flags the instance when the stored LOD changed.
#pragma once

#include <cstdint>

#include "port/cull/types.h"

namespace hr::port::cull {

/// cull_instance_lod_nibble_store: parity = w[[[g_84ca6db8]]+0xc] (game logic: the frame parity, I; bit 0 read)
void cull_instance_lod_nibble_store(Instance& inst, uint8_t lod, uint32_t view, uint32_t parity);

}  // namespace hr::port::cull
