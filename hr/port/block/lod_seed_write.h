// Verified against shape_block_lod_seed_write 0x800a9540..0x800ac064 by line on 2026-11-27: 0 deviations fixed
// (2762 insns, whole; the out-of-line blocks run to 0x800ac064; the hook lod_seed_unit's span 0x800a967c..0x800a9778
// with its blocks 0x800aaef0, 0x800ab084..0x800ab110 and 0x800ab43c.. is described, not ported).
//
// Per entry (an instance and its placement), in the code's order:
//   - the box: the placement's bounds record ([[P+0x58]+0xc8], +0xbc..+0xd0) unless null or all six zero, else
//     (r, r, r) / (-r, -r, -r) from the instance's sphere radius;
//   - the four GameModelController_GeneralInstanceParam0..3 floats from the placement's BYML (P+0xb0; 1.0 default);
//   - the model unit when its controller is ready (a hook: engine thread and resource state);
//   - GameModelController_LodMaxLevelDistScale and _LodStartDistCoef (1.0 default); with a unit they go to its info
//     Q+0x44 / Q+0x40, and with Q flag bit 18 the int "WaterFogType" becomes c4 row 5's w;
//   - c4 writes: without a unit, or with one that has an instance set ([unit+0x48]), into the instance's ring
//     (its next copy); otherwise into every shape of the unit (each shape's next copy, all its view slots). Seed
//     (member 2), then member 14's rows 1 (scale, max scale), 2 (box min, 0), 3 (box max, 0), 7 (the four params),
//     5 (P+0x18..+0x20, fog type), 6 (the entry's +0x18 word, 0, 0, 0); each marks its dirty bits;
//   - P+0x14 |= 0x100000 (an atomic or).
// The seed stores are render/cull_cpu_shapes.h shape_instance_seed_store / shape_unit_seed_write (the unit path's
// seed loop 0x800a9f84..0x800aa0d4 is that function inlined). The BYML lookups are param/byml_dict.h.
#pragma once

#include <cstdint>

#include "port/block/types.h"
#include "port/model/unit_info_lod.h"
#include "port/param/byml_dict.h"

namespace hr::port::block {

/// The placement's bounds record ([[P+0x58]+0xc8]). Owner: engine (game logic)
struct LodSeedBounds {
    float box_max[3] = {};   // +0xbc..+0xc4
    float box_min[3] = {};   // +0xc8..+0xd0
};

/// The placement P = [instance+0x18]. Owner: engine (game logic)
struct LodSeedPlacement {
    uint32_t flags = 0;                       // +0x14: kLodSeedWritten set at the end (atomic)
    uint32_t row5[3] = {};                    // +0x18..+0x20: c4 member 14 row 5 xyz (meaning U)
    const LodSeedBounds* bounds = nullptr;    // [[+0x58]+0xc8]
    param::BymlIter params;                   // +0xb0: the user parameters (GameModelController_*)
    // +0x08 the hash: ShapeInstance::placement_hash; +0x68 the controller: lod_seed_unit
};

constexpr uint32_t kLodSeedWritten = 0x100000;   // LodSeedPlacement::flags

/// The model unit (r = [[[P+0x68]+8]]). Owner: engine
struct LodSeedUnit {
    ShapeUnit shapes;                        // the unit read as ShapeUnit (+0x14, +0xf4, +0x100, +0x160, vtable +0x1e8)
    model::UnitInfoLod* info = nullptr;      // [[+0x78]+0x18]: Q
    bool has_instance_set = false;           // [+0x48] != 0: the c4 writes go to the instance
};

/// One list entry (0x20 bytes)
struct LodSeedEntry {
    ShapeInstance* inst = nullptr;           // +0x08
    LodSeedPlacement* placement = nullptr;   // [inst+0x18]
    uint32_t word_18 = 0;                    // +0x18: c4 member 14 row 6 x (meaning U)
};

/// The argument (x0)
struct LodSeedList {
    int32_t count = 0;                       // +0x00 (ldrsw)
    LodSeedEntry* entries = nullptr;         // +0x08
};

/// The integration, 0x800a967c..0x800a9778: the controller C = [P+0x68]; its unit [[C+8]] when [C] and the byte
/// at [[C]+0xa0] are non-zero, [C+8] is non-null, the resource state checks on the current thread pass ([C+8] and the
/// 0x28-byte records at [[C+8]+0x38]: states 6 / 7 / 8 / 0xe of their +0x10 objects, the TLS thread range of
/// [g_84ca34c0]+0x98..+0xa0) and C+0x3c bit 16 is set (ldapr); null otherwise. Engine runtime state.
LodSeedUnit* lod_seed_unit(LodSeedPlacement& placement);

/// shape_block_lod_seed_write 0x800a9540(list)
void shape_block_lod_seed_write(LodSeedList& list, const MemberTable& tab);

}  // namespace hr::port::block
