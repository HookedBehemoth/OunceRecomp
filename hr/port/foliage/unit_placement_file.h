// Verified against foliage_unit_placement_file_load 0x80c63b80..0x80c63e6c by line on 2026-11-27: 0 deviations fixed
//
// Translation unit (I): foliage_unit_placement_file_load 0x80c63b80..0x80c63e6c, followed by f_80c63e70 (the grid
// placement block fill); its neighbours are cull_scene_blocks_init 0x80c62260 (its caller, twice: LowTree and Ornament
// file records) and foliage_ctx_scene_setup 0x80c62200. Likely original unit: the foliage scene's placement loading.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "port/foliage/types.h"

namespace hr::port::foliage {

/// The load handle (a1): its first bytes
struct PlacementLoadHandle {
    GuestAddr address = 0;
    uint8_t state = 0;                  // +0x00: bit 1 a load is pending; the low nibble the state (2: requested)
    uint8_t unk_01 = 0;                 // +0x01: set to 1 with a request
    uint32_t status = 0;                // +0x04: 0 requested, 8 refused (a load was pending)
    // +0x08: the pending load (its name at +0x2e0, the debug print's "previous file")
};

/// The request the function posts (f_8002f220(g_84ea2fe0, handle, path, args)): the path and the args' label; the rest
/// of the args object (vtable g_84b38d10 + 0x10, h 0x101 at +8, word 0x01010100 at +0x18, &g_83f04f8c at +0x68) is
/// constant here
struct PlacementLoadRequest {
    std::string path;                   // "Foliage/Placement/<folder>/<banc>.<kind>.flnt" (format 0x83e21963), <= 0xff chars
    std::string label;                  // "Foliage:<kind>(<banc>)" (format 0x83d78b8f, f_803874a0), <= 0xff chars
};

/// The kind names (0x83f0ffe0 + the offsets {0, 9} at 0x83f0fff4; kind > 1 or a negative offset: "" at 0x83cfdd43)
inline std::string_view placement_kind_name(uint32_t kind) {
    if (kind > 1) return "";
    return kind == 0 ? "LowTree" : "Ornament";
}

/// foliage_unit_placement_file_load 0x80c63b80 (rec, handle, folder, banc). For an enabled unit record, clears its
/// filled bit and formats the kind's placement path and the load's label. A handle with no pending load gets the
/// request (status 0, state (state & 0xf0) | 2, +1 = 1) and the returned request is to be posted; a pending one gets
/// status 8 and no request (the engine prints both file names). Returns whether a request is posted.
bool foliage_unit_placement_file_load(UnitRecord& rec, PlacementLoadHandle& handle, std::string_view folder,
                                      std::string_view banc, PlacementLoadRequest& request);

}  // namespace hr::port::foliage
