// The terrain run on the verified ports (hr/port/terrain): the record mask by tera_view_mask_build (0x8043d720) from the
// handed-over inputs (SceneInputs::TerrainSelection::MaskInputs) on the handed-over records; the engine's mask is the
// check value (first differing word logged).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "scene_inputs.h"

namespace hr {

/// tera_view_mask_build on sel.records with sel.mask_in (occluder: the main view's occluder block, engine_occluder, when
/// the call had one). False: the inputs were not handed over (or the occluder block is not whole); why says so.
/// mask: as TerrainSelection::mask (2 bits a record index), at least sel.mask's size
bool terrain_port_mask(const SceneInputs::TerrainSelection& sel, const std::vector<uint8_t>* occluder,
                       std::vector<uint64_t>& mask, std::string& why);

/// tera_ground_select (0x807f75e0, with its post-walk parts) on sel.select_in. out: sel with the port's records, seams,
/// post block and nodes (guest addresses as the engine's, so the drawers read them as the hand-over); check: the first
/// difference against sel's (the engine's), or "equal". False: not run (why: inputs missing, mode 3D, the walk not taken)
bool terrain_port_select(const SceneInputs::TerrainSelection& sel, SceneInputs::TerrainSelection& out, std::string& check,
                         std::string& why);

/// The alignment a buffer's vfunc +0x28 gave at the call (0: not one of terrain_port_select's)
uint32_t terrain_port_alignment(const void* buffer);

/// "equal (n bytes)" or the first differing 64-bit word: index, port, engine; over the first `bytes` bytes (the engine's
/// memset, (2 w7 + 7) / 8: the bytes handed over)
std::string terrain_mask_check(const std::vector<uint64_t>& port, const std::vector<uint64_t>& engine, size_t bytes);

}  // namespace hr
