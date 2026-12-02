// The terrain on libs tera (N7, docs/graphics/seam/takeover.md): hr's selection (tera::GroundSelect from the handed-over
// select inputs, SceneInputs::TerrainSelection::SelectInputs) and record mask (tera::ViewMaskBuild from the mask call's
// handed-over inputs, MaskInputs, on hr's records) drive the terrain draws; the engine's records, seams, post block and
// mask are compared through hr::port_check at the same present.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "scene_inputs.h"

namespace hr {

/// The stage hr draws: terrain_port_select on sel.select_in (sel's own, the engine's, records when not handed over), then
/// terrain_port_mask on those records (the engine's mask when the inputs are not handed over). Each of hr's results is
/// compared with the engine's (sel) through hr::port_check at sel.present, items "terrain <what>: ground select records /
/// z seams / x seams / post block" and "terrain <what>: view mask". out: the stage to draw; log: whose parts it holds.
/// False: no mask (neither hr's nor the engine's): nothing to draw
bool terrain_stage_run(const SceneInputs::TerrainSelection& sel, const ViewOccluder* occluder, const std::string& what,
                       SceneInputs::TerrainSelection& out, std::string& log);

/// tera::ViewMaskBuild on sel.records with sel.mask_in (occluder: the main view's parsed occluder, engine_occluder, when
/// the call had one; w7, the record count, is sel.records'). False: the inputs were not handed over (or the occluder is
/// missing); why says so. mask: as TerrainSelection::mask (2 bits a record index), at least sel.mask's size
bool terrain_port_mask(const SceneInputs::TerrainSelection& sel, const ViewOccluder* occluder,
                       std::vector<uint64_t>& mask, std::string& why);

/// tera_ground_select (with its post-walk parts) on sel.select_in. out: sel with the port's records, seams, post block and
/// nodes (guest addresses as the engine's, so the drawers read them as the hand-over); ids_check: tera::SceneNodeIds on
/// the handed tree against the handed node ids and levels, empty when equal. False: not run (why: inputs missing, mode
/// 3D, the walk not taken)
bool terrain_port_select(const SceneInputs::TerrainSelection& sel, SceneInputs::TerrainSelection& out, std::string& ids_check,
                         std::string& why);

/// The alignment a buffer's vfunc +0x28 gave at the call (0: not one of terrain_port_select's)
uint32_t terrain_port_alignment(const void* buffer);

}  // namespace hr
