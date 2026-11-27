// Verified against 0x814f1400 .. 0x814f14b0 by line on 2026-11-27: 0 deviations fixed
//   (hygiene, no behaviour change: the madd index done in uint32 so it wraps as madd w does.)
// f_814f1400 0x814f1400..0x814f14b0: a material's shared dirty mask spread into every copy's mask.
//
// Caller: ubo_material_copy_write 0x8009b7b0 (bl at 0x8009b7d8, with mat + 0x10).
//
// Fields read and written (the struct at mat+0x10; owner: the material, written by model_unit_material_param_set
// 0x80513400 (+0x00 words, +0x1c bit 0) and ubo_material_copy_write (+0x1d)):
//   +0x00 q   the shared mask (w words)           read, cleared
//   +0x08 q   the per-copy masks (copy c at +4 w c) read, ORed
//   +0x10 w   the copy count                      read
//   +0x14 w   the mask's word count w             read
//   +0x18 w   (U: non-zero needed)                read
//   +0x1c b   bit 0: the shared mask has bits      read, cleared
//   +0x1d b   one bit per copy: that copy is dirty set to 0xff
//
// Rule (C): with +0x1c bit 0: when copies >= 2, +0x18 >= 1 and words >= 1, each word i of the shared mask is ORed into
// word i of every copy's mask and cleared; then +0x1d = 0xff and +0x1c bit 0 is cleared (also when the gate fails).
#pragma once

#include <cstdint>

namespace hr::port {

/// The dirty state at mat+0x10 (offsets relative to it; mat offsets in brackets)
struct MatDirty {
    uint32_t* q00_shared = nullptr;     // [mat+0x10]
    uint32_t* q08_copies = nullptr;     // [mat+0x18]
    int32_t w10_copies = 0;             // [mat+0x20]
    int32_t w14_words = 0;              // [mat+0x24]
    int32_t w18 = 0;                    // [mat+0x28] U
    uint8_t b1c_flags = 0;              // [mat+0x2c] bit 0: shared bits pending
    uint8_t b1d_copy_dirty = 0;         // [mat+0x2d]
};

/// f_814f1400
void param_dirty_spread(MatDirty& d);

}  // namespace hr::port
