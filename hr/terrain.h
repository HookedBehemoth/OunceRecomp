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
#include <optional>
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
    // (the game's ending for the baked light files, libs TerrainComponent::bake_variant; not set: TerrainOptions::bake_variants)
    std::optional<std::string> bake_variant;
    std::vector<std::string> bake_variants(const std::vector<std::string>& otherwise) const {
        if (!bake_variant) return otherwise;
        return bake_variant->empty() ? std::vector<std::string>{""} : std::vector<std::string>{*bake_variant, ""};
    }
};

/// TerrainOptions::bake_variants for a map's GameBancParam TerrainSceneCategoryForBake (its hash).
/// STOPGAP(terrain-bake-category): 3748694268 seen on HyruleField_Adult, 3784557986 on the child maps; none (the Deku
/// Tree, whose .child. bake files are all zero): the plain files first
inline std::vector<std::string> terrain_bake_variants(uint32_t category) {
    if (category == 3748694268u) return {"adult", "", "child"};
    if (category == 0) return {"", "child", "adult"};
    return {"child", "", "adult"};
}

/// The main view's frustum for the terrain's visibility test (f_8043d720 0x8043d720 with the planes of f_8043e080
/// 0x8043e080): 6 world planes (n, d) with n pointing out of the frustum (a point p is outside a plane when n.p > d),
/// and the world AABB of the frustum's 8 corners (F+0x250..+0x264)
struct TerrainFrustum {
    float planes[6][4] = {};
    float min[3] = {}, max[3] = {};
    // (the AABB pre-test: f_8043e080 sets it only when its far argument s0 is negative (F's own far); the env cube's
    // build passes s0 = [G+0xf00] = 1000 (mirror_draw_30), which also sets the far plane, and has none)
    bool box_test = true;
};

/// The frustum of a camera as the frustum class F holds it (libs/docs/gsys-culling.md): view (world
/// to view, 3x4 rows), fovy (radians), aspect, near, far and the projection offset.
/// With t = tan(fovy / 2): T = t (1 + 2 oy), B = -t (1 - 2 oy), L = -t aspect (1 - 2 ox), R = t aspect (1 + 2 ox); the
/// four side planes pass through the eye, the near plane through eye - near Z and the far plane through eye - far Z
/// (Z the view's third axis in world space; f_8043e080 0x8043e0b0..0x8043e300)
TerrainFrustum terrain_frustum(const float view[12], float fovy, float aspect, float near_, float far_,
                               const float offset[2]);

struct TerrainOptions {
    float eye[3] = {0, 0, 0};
    // (the bake files' variant: tried in this order (".child." -> "<area>.child.bake_ao.extm"; "" the plain file))
    std::vector<std::string> bake_variants{"child", "", "adult"};
    bool depth_passes = true;   // (also the prepass / cascade draws: Draw::depth[0] and [1])
    // (the main view's visibility test: when set, a tile is drawn only when its box and every ancestor node's box pass
    // f_8043d720's pre-test and plane test; the others become cascade-only draws (shadow_only) and keep their env cube
    // draws (STOPGAP(terrain-view-select): the cascades' planes). STOPGAP(terrain-occluder): the occluder grid O, the test after the planes,
    // is not applied; STOPGAP(terrain-deformer-y): the scene's deformer y offsets (scene+0x2d58) are taken as 0)
    bool frustum_test = false;
    TerrainFrustum frustum;
    // (the env cube's faces: per face, the planes f_8043e080 builds from the face's camera record (camera 0 of the cube's
    // render view, one face per frame, +x -x +y -y +z -z) with the far argument s0 = [G+0xf00]: near 0.1 and far s0,
    // no box pre-test (TerrainFrustum::box_test clear); the cascade flag clear and O = 0 (pass byte 7). Sets each cube
    // draw's Draw::cube_faces and TerrainStats::cube)
    bool cube_test = false;
    TerrainFrustum cube[6];
};

struct TerrainStats {
    uint32_t scenes = 0, tiles = 0, lod0 = 0, grid16 = 0, textures = 0, culled = 0;
    uint32_t cube[6][3] = {};   // (the tiles that pass cube face f's test, by class (TerrainOptions::cube_test))
    std::vector<std::string> notes;
};

/// The terrain drawn from the engine's selection (the port's records, hr/terrain_records.h): the TeraTerrain shapes'
/// programs per pass slot (the material driver's choice with the option callback's tera_render_type,
/// libs tera_GridMesh.h) and one record patch's draw, its textures loaded on first use from the scene's
/// tiles (the deepest area with the kind's file around the record's square). Owned by the terrain model
/// (GpuModel::terrain)
class TerrainTiles {
public:
    enum Slot { kSlotMaterial, kSlotZPrepass, kSlotDepthShadow, kSlotCubemap, kSlots };
    struct ShapeProg {
        const ShadingModel* sm = nullptr;
        uint32_t index = 0;
        const Program* p = nullptr;
    };
    struct Shape {
        std::string name, material;
        ShapeProg slot[kSlots];
    };
    std::vector<Shape> shapes;   // (Terrain.TeraTerrain's, in file order)
    /// The draw of a record patch: shape `shape`'s program for `slot`, mesh 0 (the 32 grid) or 1 (the 16 grid), the
    /// record's square (corner x0 / z0, side s, world metres), its block `user1` (gsys_user1, the port's). False: why
    /// levels: per texture kind (height, normal, material, bake_ao, bake_gi, custom) the quadtree level of the node it
    /// is bound from: the record's texture entry's main node (height) and extras[0..4] (normal, material, bake_ao,
    /// bake_gi, custom: draw_deformable_model's rebinds k = 2, 3, 6, 7, 8 with the descriptors of kinds 0x08, 0x01, 0x8a,
    /// 0x92, 0x9a, resource slots 1..5 by the tscb's file type order: hr/port/terrain/resource_slots.h); the node's
    /// square is the scene root's at that level around the square. -1: a null node (the finest area with the file)
    /// scene: the selection's TeraScene's load name as the game passed it (e.g. "TerrainArc/HyruleField_02"), which
    /// picks the scene the record's textures come from (empty: not handed over, the first scene holding the square).
    /// scene_y: the TeraScene's y offset (T+0x34), gsys_user0 +0x14 (null: the placing actor's y the load took)
    bool make(size_t shape, Slot slot, int mesh, float x0, float z0, float s, const int levels[6], const std::string& scene, const float root[3], const std::vector<uint8_t>& user1,
              Draw& out, std::string& why, const float* scene_y = nullptr);
    TerrainTiles();
    ~TerrainTiles();
    struct Impl;
    std::unique_ptr<Impl> m;
};

/// The scenes' tiles for opt.eye as draws of `out` (which is unloaded first and adopts the buffers and images)
bool load_terrain(Device& dev, Pool& pool, ProgramCache& programs, Assets& assets, const std::vector<TerrainScene>& scenes,
                  const TerrainOptions& opt, GpuModel& out, TerrainStats& st, std::string& error);

/// The normal map of a 260x260 height tile (h / max height): RG8, 9 mips (mip-major), as gen_normalmap
/// makes it (k = 1/1040, the samples clamped to the edge; each mip one bilinear sample of the one before)
std::vector<uint8_t> terrain_normal_map(const float* height, uint32_t size, uint32_t mips);

}  // namespace hr
