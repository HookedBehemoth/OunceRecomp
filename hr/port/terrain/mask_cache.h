// Verified against draw_deformable_model 0x80435ffc..0x80436140 (+ 0x80436ca4..0x80436d18, 0x80436d7c..0x80436dd8, 0x80436e10, 0x80436ffc..0x8043701c, 0x80437e38) by line on 2026-11-27: 0 deviations fixed
// The Ground stage drawer's record mask cache: draw_deformable_model 0x80435bc0's block 0x80435ffc..0x80436140 (91
// instructions, after the pass gates 0x80435fd4..0x80435ff8 that terrain/ground_draw's tera_shape_gate ports) with its
// branches 0x80436ca4..0x80436d18 (the fourth probe's tail, the rebuild and its call of tera_view_mask_build at
// 0x80436d10), 0x80436d7c..0x80436dd8 (the camera clamp, the miss slot), 0x80436e10 (the far override), 0x80436ffc..
// 0x8043701c (the occluder of passes 0 / 3) and 0x80437e38 (the core number). Same unit as terrain/ground_draw and
// terrain/view_mask.
//
// The drawer keeps a table of record masks (drawer +0x90 count, +0x98 entries of 0x208 bytes), each tagged with the
// key (drawer view << 16 | tera view << 8 | camera index) and the camera's stamp (camera record +0x46c). The first
// 8 * workers entries are searched in order for the key and the stamp; a hit is used as it is. Without a hit (or when
// the draw context's byte +3 bit 4 is set, or there are no workers) the slot 8 * workers + core index is taken (entry 0
// when that is past the table), and when its key or stamp differ it is retagged and rebuilt with tera_view_mask_build.
// The mask the shape loop draws with (tera_ground_draws' `mask`) is the entry's +0.
//
// Inputs (all game state, I): the drawer's table (its contents persist across frames: the port reads and writes it in
// place), the draw context's bytes +3, +0x38, +0x39, +0x63 and its camera table [ctx+0x18], the worker count
// b[[[[g_84c9f1e8]]+0x68]+0x240], and tera_view_mask_build's inputs (terrain/view_mask.h).
#pragma once

#include <cstdint>

#include "port/terrain/view_mask.h"

namespace hr::port::terrain {

/// One cached record mask (0x208 bytes; drawer [+0x98] + 0x208 i)
struct TeraMaskCacheEntry {
    uint64_t mask[64];                  // +0x000 (tera_view_mask_build's output: 2 bits per record, 2048 records)
    uint32_t stamp;                     // +0x200 (the camera's stamp, camera record +0x46c, when built)
    uint32_t key;                       // +0x204 (drawer view << 16 | tera view << 8 | camera index)
};
static_assert(sizeof(TeraMaskCacheEntry) == 0x208);
static_assert(__builtin_offsetof(TeraMaskCacheEntry, stamp) == 0x200);

/// The drawer's table (draw_deformable_model's x0 = x15: +0x90, +0x98)
struct TeraMaskCache {
    uint32_t count;                     // +0x90
    uint8_t unk_94[0x4];
    TeraMaskCacheEntry* entries;        // +0x98
};

/// One camera record of the draw context's camera table (0x480 bytes)
struct TeraCameraSlot {
    uint8_t unk_000[0x60];
    TeraMaskCamera camera;              // +0x060 (tera_view_mask_build's x4)
    uint8_t unk_2cc[0x46c - 0x60 - sizeof(TeraMaskCamera)];
    uint32_t stamp;                     // +0x46c (U: a frame / update counter; compared and copied only)
    uint8_t unk_470[0x480 - 0x470];
};
static_assert(sizeof(TeraCameraSlot) == 0x480);
static_assert(__builtin_offsetof(TeraCameraSlot, stamp) == 0x46c);

/// The camera table [ctx+0x18]
struct TeraCameraTable {
    uint8_t unk_00[0x10];
    uint32_t count;                     // +0x10 (an index >= the count reads slot 0 for the stamp)
    uint8_t unk_14[0x4];
    const TeraCameraSlot* slots;        // +0x18
};
static_assert(__builtin_offsetof(TeraCameraTable, slots) == 0x18);

/// The cache's inputs (draw_deformable_model's registers at 0x80435ffc)
struct TeraMaskCacheArgs {
    TeraMaskCache* cache;               // x15 = the drawer (a0): +0x90 / +0x98
    uint32_t drawer_view;               // w1 (a1: the key's bits 16..31; also the view entry index)
    const uint8_t* ctx;                 // [x2] = the draw context: b[+3] bit 4 (no search), b[+0x38] the tera view,
                                        //  b[+0x39] the pass byte, b[+0x63] the camera index
    const TeraCameraTable* cameras;     // [ctx+0x18]
    uint8_t workers;                    // b[[[[g_84c9f1e8]]+0x68]+0x240] (x19 = [g_84c9f1e8], 0x80435c9c)
    uint32_t tls_slot;                  // w[[g_84ca78d0]] (os_core.h)
    // tera_view_mask_build's other inputs on a rebuild
    const TeraDeformableList* deformables;   // x25 = [a0+0x18] (S): its list at +0x2d58
    const TeraMaskOccluder* occluder;   // passes 0 / 3: [[S+0x1e30] + 0xf8 * (w1 < w[S+0x1e28] ? w1 : 0) + 0xd0]
                                        //  (0x80436ffc); taken only in those passes, else null (0x80435ff8)
    const TeraGroundStage* stage;       // [sp+0x108]: its list +0xa0 (count) / +0xa8 (records)
    float alt_far;                      // f[[[g_84ca7c50]]+0x1e0] (pass 7 only; else -1, 0x80436e10)
    const TeraCascadeSystem* cascades;  // tera_view_mask_build's cascade system
};

/// 0x80435ffc..0x80436140: the entry whose mask the shape draws with (rebuilt when stale)
TeraMaskCacheEntry* tera_mask_cache_lookup(const TeraMaskCacheArgs& a);

}  // namespace hr::port::terrain
