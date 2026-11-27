// Verified against 0x8366d170 .. 0x8366d20c, 0x835b2190 .. 0x835b21e8 by line on 2026-11-27: 0 deviations fixed
// What the per-view instance cull leaves for the passes: the view's visible list and the instance's per-view LOD.
//
//   cull_visible_list_add  0x8366d170..0x8366d20c  appends a 0x28-byte entry to the view's visible list
//   f_835b2190             0x835b2190..0x835b21e8  instance_lod_nibble_store: the view's LOD into [I+0x6c]
//
// Callers: 126 bl sites each, the per-view instance cull's template instances (cull_instances_view 0x8363c470 at
// 0x8363c85c / 0x8363c824, hr/port/cull_instances_view.cpp).
//
// Fields read (owner):
//   cull_visible_list_add: L+0 w (ldrsw), L+8 q (the entries); I+8 records → rec+0x18 q, rec+0x28 w (U: writer);
//     I+0x10 q, I+0x80 w, I+0x84 h, I+0x86 h (bit 9), I+0x88 h, I+0x90 q (port: the instance set)
//   f_835b2190: w[[[g_84ca6db8]]+0xc] bit 0 (game logic: the frame parity, I), I+0x6c w, I+0x86 h
#pragma once

#include <cstdint>

#include "port/cull_types.h"

namespace hr::port {

/// A visible list entry (0x28 bytes in the engine)
struct VisibleEntry {
    uint64_t q00 = 0;    // [I+0x10]
    uint64_t q08 = 0;    // [I+0x90] when I+0x86 bit 9, else 0
    uint64_t q10 = 0;    // rec+0x18
    uint32_t w18 = 0;    // rec+0x28
    uint32_t w1c = 0;    // the mask (rec+8)
    uint32_t w20 = 0;    // [I+0x80]
    uint16_t h24 = 0;    // ((h[I+0x88] >> 2) & 3) · h[I+0x84] + (h[I+0x88] & 3)
    uint8_t b26 = 0;     // the LOD (rec+0x14)
};

/// A view's visible list header ([[model+0x48]+0x38] + 0x10·view)
struct VisibleList {
    int32_t w00 = 0;               // the count
    VisibleEntry* q08 = nullptr;   // the entries (the arena's cursor; null: count only)
};

/// cull_visible_list_add(L, I, view, mask, lod)
void cull_visible_list_add(VisibleList& list, const Instance& inst, int32_t view, uint32_t mask, uint8_t lod);

/// f_835b2190(I, lod, view): parity = w[[[g_84ca6db8]]+0xc]
void instance_lod_nibble_store(Instance& inst, uint8_t lod, uint32_t view, uint32_t parity);

}  // namespace hr::port
