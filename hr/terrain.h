// The terrain: TerrainArc scenes (.tscb) and their TARB tiles drawn with the game's
// TerrainGround programs. A scene's tiles are chosen for one eye with the game's LOD ranges and leaf test and
// a CDLOD child walk (STOPGAP(terrain-lod): the game's walk is read only in part); each becomes a
// draw of the 32- or 16-cell grid (u16 triangle strips with primitive restart, base instance log2 N) with its own
// gsys_user1 block and the scene's gsys_user0 block; the tile textures (height, material, bake_ao, bake_gi, custom)
// come from the tile files (block-linear GPU parts deswizzled) and the normal map is made on the CPU from the height
// as tera_common.sharcb's gen_normalmap makes it. All draws of all the scenes are one GpuModel the renderer draws like any other (adopt()).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "assets.h"
#include "gpu.h"
#include "model.h"
#include "pool.h"
#include "translate.h"

namespace hr {

/// A terrain scene placed in the world: TerrainArc/<scene>.tscb from the romfs, or from an actor pack (pack: the romfs
/// path of the SARC that holds TerrainArc/<scene>.tscb); offset: the placing actor's translate (the root area is
/// centred on its x / z; its y is added to the heights, gsys_user0 +0x14)
struct TerrainScene {
    std::string scene, pack;
    float offset[3] = {0, 0, 0};
};

/// TerrainOptions::bake_variants for a map's GameBancParam TerrainSceneCategoryForBake (its hash).
/// STOPGAP(terrain-bake-category): 3748694268 seen on HyruleField_Adult, 3784557986 on the child maps; none (the Deku
/// Tree, whose .child. bake files are all zero): the plain files first
inline std::vector<std::string> terrain_bake_variants(uint32_t category) {
    if (category == 3748694268u) return {"adult", "", "child"};
    if (category == 0) return {"", "child", "adult"};
    return {"child", "", "adult"};
}

struct TerrainOptions {
    float eye[3] = {0, 0, 0};
    // (the bake files' variant: tried in this order (".child." -> "<area>.child.bake_ao.extm"; "" the plain file))
    std::vector<std::string> bake_variants{"child", "", "adult"};
    bool depth_passes = true;   // (also the prepass / cascade draws: Draw::depth[0] and [1])
};

struct TerrainStats {
    uint32_t scenes = 0, tiles = 0, lod0 = 0, grid16 = 0, textures = 0;
    std::vector<std::string> notes;
};

/// The scenes' tiles for opt.eye as draws of `out` (which is unloaded first and adopts the buffers and images)
bool load_terrain(Device& dev, Pool& pool, ProgramCache& programs, Assets& assets, const std::vector<TerrainScene>& scenes,
                  const TerrainOptions& opt, GpuModel& out, TerrainStats& st, std::string& error);

/// The normal map of a 260x260 height tile (h / max height): RG8, 9 mips (mip-major), as gen_normalmap
/// makes it (k = 1/1040, the samples clamped to the edge; each mip one bilinear sample of the one before)
std::vector<uint8_t> terrain_normal_map(const float* height, uint32_t size, uint32_t mips);

}  // namespace hr
