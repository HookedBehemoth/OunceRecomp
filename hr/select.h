// Program selection: the shading model and program the game picks for (material, shape skin weight count, pass
// slot). A port of tools/dump/program_select.py (g3d_material_shader_setup 0x81279cd0,
// model_material_static_key_build 0x80451460, g3d_shader_program_update 0x814f1f50): the static key from the options'
// defaults, the material's options and five gsys options from its render infos; the dynamic key from gsys_weight and
// the slot's gsys_assign_type after the fallback chain; the sets "<model>_meshlet_*_override" before "<model>" as the
// material's gsys_meshlet_override asks. The override sets' gsys_meshlet_* options are runtime data: left free.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "bfres.h"
#include "bfsha.h"

namespace hr {

enum PassSlot : int {
    SLOT_MATERIAL = 0, SLOT_ZONLY, SLOT_ZPREPASS, SLOT_GBUFFER, SLOT_DEPTH_SILHOUETTE, SLOT_DILATE, SLOT_REFLECTION,
    SLOT_CUBEMAP, SLOT_DEPTHSHADOW, SLOT_XLU_ZPREPASS, SLOT_VISUALIZE, SLOT_USER0, SLOT_COUNT = 23
};

struct Selection {
    const ShadingModel* model = nullptr;
    std::vector<uint32_t> programs;   // (one, or the candidates when free options remain)
};

/// The program for slot; false: none (the slot draws nothing). archive: the material's assign's archive, by name.
/// base_only: only the "<model>" set, not the meshlet override sets (a meshlet shape the zoo decoded to triangles)
/// dynamic: further dynamic options by name and choice value, as a model option callback adds them (the terrain's
/// tera_render_type, hr/port/terrain/shape_lookup.h); an option not named takes its default
bool select_program(const Bfsha& archive, const Material& mat, uint32_t skin_count, int slot, Selection& out, bool base_only = false,
                    const std::vector<std::pair<std::string, std::string>>& dynamic = {});
/// The static key the material gives a shading model (tests, logs)
std::vector<uint32_t> static_key(const ShadingModel& sm, const Material& mat);

}  // namespace hr
