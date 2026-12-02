// A model on the GPU: its BFRES's vertex and index data in one buffer, its materials' textures from the prepared store
// (in the pools' set), and per drawable shape the program the game picks for a pass slot (select.h), translated, with
// what its draw binds: the vertex fetch per generic, the material block (the archive's defaults with the BFRES's shader
// params over them, by the reflected member offsets), the texture handle per sampler and the fixed-function state from
// the material's render infos. Loaded and unloaded whole.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "assets.h"
#include "gpu.h"
#include "pool.h"
#include "scene_inputs.h"
#include "translate.h"

namespace hr {

struct VertexFetch {
    bool present = false;        // (false: the attribute is unset: reads (0, 0, 0, 1))
    uint32_t binding = 0, offset = 0, stride = 0;
    uint64_t data_off = 0;       // (the stream's start in the model's buffer)
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint8_t code = 0;            // (Eden's VERTEX_CONVERT_* | width << 4 | (components - 1) << 6)
    uint32_t divisor = 0;        // (NVN's stream divisor: 0 per vertex, else per instance (renderer/vk_draw.cpp's rule))
};

struct Draw {
    uint32_t shape = 0;
    std::string label;   // (shape__material, for reports and the draw dump)
    uint32_t material_index = 0;   // (the shape's material in the model: the bake files' OriginalMaterialIndex)
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // (object -> world, 3x4 rows: a shape with no skin weights)
    const ShadingModel* model = nullptr;
    uint32_t program = 0;
    ProgramInfo info;
    const Program* prog = nullptr;
    VertexFetch fetch[16];
    uint64_t index_off = 0;
    uint32_t index_count = 0, first_vertex = 0;
    VkIndexType index_type = VK_INDEX_TYPE_UINT16;
    int own_lod = 0;   // (the shape's LOD the own mesh above is: 0, the env cube's draw its last; -1 none of the file's)
    /// The shape's LOD meshes (the bfres FSHP's, LOD 0 first), the instance LOD choice picks one per instance and view
    /// (renderer.cpp, "the instance LOD"); empty: the draw has its own mesh only (a meshlet shape, the env cube's, a mesh
    /// that is not u16 / u32 triangles inside the file)
    struct Lod {
        uint64_t index_off = 0;
        uint32_t index_count = 0, first_vertex = 0;
        VkIndexType index_type = VK_INDEX_TYPE_UINT16;
    };
    std::vector<Lod> lods;
    uint8_t lod_count = 0;   // (the shape's LOD count b[SR+0x69c], Shape::lod_count)
    bool meshlet = false;    // (the shape is encoded: its own mesh is the decoded meshlet LOD 0)
    std::vector<uint8_t> material;          // (the material block's bytes, gsys_material)
    std::vector<int32_t> sampler_image;     // (per sampler of the shading model: the image id, -1 unused)
    std::vector<int32_t> sampler_id;        // (and its sampler's id in the pools, from the material's record)
    std::vector<int8_t> sampler_neutral;    // (or: 0 a system sampler, the scene input names it; 1 + Neutral a fixed one; -1 none)
    std::vector<int16_t> sampler_slot;      // (and the material's sampler it is assigned to; -1: none)
    std::vector<std::string> sampler_desc;  // (per sampler, for the draw dump: the texture's name, size, mips and VkFormat, and
                                            // the sampler's wrap / filter; empty when unused or a system sampler)
    VkCullModeFlags cull = VK_CULL_MODE_BACK_BIT;
    // (a translucent material: drawn after the opaque ones, back to front, blended as its render infos say)
    bool translucent = false;
    VkBool32 blend = VK_FALSE;
    VkColorBlendEquationEXT blend_eq{VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD};
    float center[3] = {};   // (its positions' box centre, world: the translucent order)
    float sphere[4] = {0, 0, 0, -1};   // (the shape's FSHP bounding sphere, in its vertices' space; -1: none)
    // (a record the per-cascade cull tests in place of GpuModel::shape_rec's (fixed_rec): the terrain's, whose model's
    // matrix buffer is its template's bones, so the record does not follow the tile (terrain.cpp))
    bool fixed_rec = false;
    float rec[4] = {0, 0, 0, -1};
    bool depth_test = true, depth_write = true;
    VkCompareOp depth_op = VK_COMPARE_OP_LESS_OR_EQUAL;
    int depth[2] = {-1, -1};   // (an opaque draw's draws for the depth passes, GpuModel::depth_slots: in depth_draws; -1 none)
    // (a second prepass draw in depth_draws, drawn after depth[0] in the main view's prepass only (-1: none): the terrain's
    // LOD-0 tile, whose prepass draws terrain_zonly 2 and program 54 (terrain.cpp))
    int prepass2 = -1;
    // (a material that only casts the dynamic sun shadow (render info gsys_dynamic_depth_shadow_only = 1, e.g. Obj_Tree_A_01's
    // billboard_shadow): drawn in the cascades (depth[1]) only, never in the colour pass or the depth prepass)
    bool shadow_only = false;
    // (a material that only casts the static depth shadow (gsys_static_depth_shadow_only = 1, e.g. Kokiri's hollow log
    // caster): also shadow_only, but drawn into the static maps (depth[1]) only, never into the cascades)
    bool static_only = false;
    // (a cube draw: bit f set when the draw is drawn in env cube face f (the terrain's per-record face test, terrain.cpp))
    uint8_t cube_faces = 0x3f;
    // (the material casts into the static maps (I, by the Kokiri map: 0% of its texels missing): render info gsys_dynamic_depth_shadow = 1, or static_only.
    // gsys_static_depth_shadow is 0 on every Kokiri material, yet the map holds their casters; it lacks those with
    // gsys_dynamic_depth_shadow 0 (the billboard trees) and the terrain (no render infos))
    bool static_caster = false;
    // (the material casts into the sun cascades (C by the game's code): render info gsys_dynamic_depth_shadow
    // or gsys_dynamic_depth_shadow_only starts with '1' (model_render_state_from_render_info 0x80451d60, f_80518380,
    // f_8051f560). A material without either does not cast. Not static_only)
    bool cascade_caster = true;
    // (a draw built outside a BFRES (terrain.h): blocks of its own by block name, bound in place of the scene's (the
    // terrain's gsys_user0 / gsys_user1); a triangle strip with primitive restart; the base instance the vertex stage
    // reads (BaseInstance))
    std::vector<std::pair<std::string, std::vector<uint8_t>>> own_blocks;
    bool strip = false;
    uint32_t base_instance = 0;
    // (a water-volume shape (instance setup f_805134c0, model_shape_pass_bits_build 0x8051f560): 1 the box (material option o_water_volume, pass bit 0x40000), 2 the surface
    // (o_water_volume_surface, 0x80000). In GpuModel::water_draws only: drawn by the water-volume pass with its own program)
    uint8_t water_volume = 0;
};

struct LoadStats {
    double parse_ms = 0, archive_ms = 0, textures_ms = 0, translate_ms = 0, upload_ms = 0, meshlet_ms = 0;
    uint32_t shapes = 0, meshlet_shapes = 0, draws = 0, textures = 0, textures_missing = 0, textures_unified = 0, programs = 0, programs_cached = 0;
    std::vector<std::string> notes;   // (what was skipped and why)
    std::vector<std::string> missing_textures;   // (the textures counted in textures_missing, by name; "(mips)" after one
                                                 // whose data is shorter than its mips)
    std::map<std::string, uint32_t> skipped;   // (shapes skipped, by reason)
    std::map<std::string, uint32_t> skipped_detail;   // (the same by the full text: the attribute, the program and why)
};

/// A texture of the prepared store (by its stored name) as an image in the pools: its id, the image (the caller frees it
/// after pool.remove_image) and its description (WxHxlayers Lmips vkFORMAT). -1: not loaded (-2: its mips are larger
/// than its data); why says why
int upload_store_texture(Device& dev, Pool& pool, Assets& assets, const std::string& stored, Image& image, std::string& desc, std::string& why);

/// An instance's world sphere [I+0x28] (x, y, z, r) from its model's sphere (GpuModel::sphere): model_world_matrix_set_full
/// 0x80828170 (0x80828258..0x808282dc), with rows the instance's 3x4 (I+0x30, each column times the scale I+0x60) and
/// scale I+0x60..+0x68: centre = rows · c + t, radius = r · max(scale). false: the model has no sphere
bool instance_world_sphere(const float model_sphere[4], const float rows[12], const float scale[3], float out[4]);
/// Each shape's record [entry+0x38] of a model whose matrix buffer is its skeleton in bind pose with no placement
/// (shape_sphere_world_update 0x800a8400 through the bind-pose bone matrices; x, y, z, r; r = -1: the shape has no sphere)
std::vector<std::array<float, 4>> bind_pose_shape_recs(const ModelRes& m);

/// A BFRES vertex attribute format (type, variant) as the vertex stage fetches it: its UINT format and conversion code
bool fetch_of(uint8_t type, uint8_t variant, VkFormat& f, uint8_t& code);

/// Store textures shared by the models of a scene (by stored name, counted): a map loads each texture once instead of
/// once per model that names it (Kokiri: 3309 loads of 1361 textures, 9.3 GB decompressed and uploaded -> 1.3 GB).
/// Must outlive the models that use it
class TextureCache {
public:
    struct Entry {
        Image image;
        int id = -1;
        std::string desc, why;
        uint32_t refs = 0;
    };
    /// The texture's entry (uploaded on first use; id < 0 when it could not be: `why` says why), its count raised
    const Entry& acquire(Device& dev, Pool& pool, Assets& assets, const std::string& stored);
    void release(const std::string& stored);
    ~TextureCache();

private:
    Device* dev_ = nullptr;
    Pool* pool_ = nullptr;
    std::map<std::string, Entry> entries_;
};

class GpuModel {
public:
    /// Loads romfs file rel and prepares its shapes' draws for pass slot `slot`
    bool load(Device& dev, Pool& pool, ProgramCache& programs, Assets& assets, const std::string& rel, int slot, LoadStats& st,
              std::string& error);
    void unload();
    /// Another texture of the store for one of its materials (a texture pattern's): its image id, -1 none
    int texture(Assets& assets, const std::string& name, LoadStats& st);
    ~GpuModel() { unload(); }
    /// A model whose draws other code built (terrain.h): its buffer and its own images (id in the pools, image) are the
    /// model's from now on and freed by unload
    void adopt(Device& dev, Pool& pool, Buffer buffer, std::vector<std::pair<int, Image>> images);

    std::string name;
    bool no_xlu = false;         // (a test: translucent shapes skipped)
    std::vector<std::string> skip_shapes;   // (a test: shapes skipped by name, --skip-shape)
    bool flat_normals = false;   // (a test: the material's normal maps (samplers _n*) replaced by a flat normal)
    /// (a material carrier of a mesh shading model, the Foliage.Foliage<Kind> files: its shapes' draws
    /// take the program whose index is the slot's gsys_assign_type (0 material, 1 zonly / depth shadow, 2 zprepass; the
    /// Foliage shading models have no options to select by) translated as a mesh program; their geometry is not drawn,
    /// the foliage draws (foliage.h) use their material block, samplers and program)
    bool mesh_programs = false;
    TextureCache* textures = nullptr;   // (set before load: textures shared with other models; else the model's own)
    std::vector<Draw> draws;
    /// The depth passes' slots (set before load; at most 2: the main view's depth prepass, the sun's cascades: SLOT_ZPREPASS,
    /// SLOT_DEPTHSHADOW, which fall back to zonly), and their draws, which the opaque draws' `depth` index
    std::vector<int> depth_slots;
    std::vector<Draw> depth_draws;
    /// The env cube's draws (the cube key job's lists hold the shapes whose material's
    /// render info gsys_cube_map or gsys_cube_map_only starts with '1', material +0x160 bits 4 / 5), each
    /// with the material's cubemap slot program (SLOT_CUBEMAP, its fallback chain); also the terrain's (terrain.cpp)
    std::vector<Draw> cube_draws;
    /// The water-volume shapes (Draw::water_volume): no model pass draws them; the water-volume pass (renderer.cpp, pass_closest_surface) draws
    /// their geometry with its own programs
    std::vector<Draw> water_draws;
    /// The terrain's patch draws from the engine's selection (terrain.h TerrainTiles; null for any other model)
    std::shared_ptr<class TerrainTiles> terrain;
    Buffer data;   // (the BFRES file's bytes: vertex and index streams at their file offsets; then decoded meshlet shapes)
    const std::vector<uint8_t>& host_bytes() const { return bytes_; }   // (data's bytes on the host: the draw range checks)
    float box_lo[3] = {0, 0, 0}, box_hi[3] = {0, 0, 0};   // (the drawn shapes' positions' bounds in world space, bind pose)
    std::vector<float> points;   // (a sample of the drawn shapes' positions, world space, bind pose: about 1024 a shape; xyz)
    /// The model's sphere [model+0x60] (x, y, z, r, model space; r < 0: none), as `cull_cpu_shapes` 0x8009c210..0x8009c330
    /// builds it from the shapes' (see model_sphere in model.cpp). The instances' world spheres come from it
    /// (instance_world_sphere)
    float sphere[4] = {0, 0, 0, -1};
    /// The model's LOD count, b[model+0x17] (n of the instance LOD choice): the largest of the drawn shapes' LOD mesh
    /// counts, at least 1 (model_unit_init, see model.cpp). 0: a shape has no LOD meshes (Draw::lods), and the model
    /// draws LOD 0
    uint32_t lod_count = 0;
    /// The model's LOD words from its files (owner: ours, from files), as model_instance_setup 0x805134c0 writes them into
    /// the unit's Q from the bfres model's user data, each looked up by name: has_only_cube_map_lod present: Q+0x88 bit 22
    /// (0x80513bb4..0x805157e8); disable_deviation present with word 0 != 0: the kind Q+0x87 = 3 (0x80513c38..0x805156d0;
    /// its other branch, kind 2 with b[unit+0x17] < 4, needs the kind before it); lod_max_deviation present with count >= 1:
    /// Q+0x48.. = its first min(count, 15) words, the rest of the 15 -1 (0x805139fc..0x80513a50, 0x80513ce4..0x80513d40);
    /// lod_ignore_low_resolutions_for_handheld present: Q+0x88 bit 23 (= Q+0x8a bit 7) = word 0 != 0 (0x8051535c..0x80515378);
    /// lod_ignore_fovy_scale_timeline present
    /// with word 0 != 0: Q+0x88 bit 24 (= Q+0x8b bit 0, 0x80514030..0x805157c8). water_volume: a material has the option
    /// o_water_volume, which sets Q+0x88 bit 18 (0x80514250, 0x80514cd8), the gate (P+0x8a bit 2) that keeps the
    /// placement's LOD coefficients out of Q+0x40 / +0x44 (f_800a9540 0x800a97e0)
    struct LodWords {
        bool only_cube_map = false, disable_deviation = false, ignore_fovy_timeline = false, water_volume = false;
        bool ignore_low_res_handheld = false;
        float max_deviation[15] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};   // (Q+0x48..+0x80)
    } lod_words;
    /// A shape's record [[model+0x100] + shape x 0x70 + 0x38] (x, y, z, r), which the per-cascade CPU cull tests
    /// (libs/docs/gsys-culling.md): shape_sphere_world_update 0x800a8400's sphere through the model's
    /// matrix buffer. place null: the buffer is the template's (an instanced model, or no placement), so the record is in
    /// model space; else the buffer carries the placement (the 3x4 rows place times each bone's). False: no sphere
    bool shape_rec(uint32_t shape, const float* place, float out[4]) const;
    /// The sphere [model+0x60] of a model without an instance set (its matrix buffer carries the placement): the shapes'
    /// records through place (shape_rec), the first copied, the others unioned in (f_800a8000), as model_sphere does it
    /// (cull_cpu_shapes 0x8009c210..0x8009c330). In world space. False: no shape has a sphere
    bool placed_sphere(const float* place, float out[4]) const;
    /// The skeleton palette in bind pose (12 floats, a 3x4 row-major matrix, an entry: smooth entries the model's world
    /// matrix, rigid ones the model's world matrix times the bone's bind matrix)
    std::vector<float> palette;
    /// The material entries' render infos model_instance_setup tests for shape flag 0x200 (0x80514940..0x8051497c): any
    /// r_nbake_cast_ao "true" (counts with the unit's IsBakeCaster), any gsys_priority_hint "vr" (M+0x15b == 3)
    bool any_bake_cast_ao = false, any_priority_vr = false;

    /// The parsed file (the mirror's skeleton pass reads its skeleton)
    const Bfres& res() const { return res_; }

private:
    Device* dev_ = nullptr;
    Pool* pool_ = nullptr;
    Bfres res_;
    std::vector<std::array<float, 12>> bone_world_;   // (the bones' model-space matrices in bind pose: the template's matrix buffer)
    std::vector<uint8_t> bytes_;   // (the file's bytes, then the decoded meshlet shapes' vertices and indices; = data)
    struct Tex {
        std::string name;
        std::string desc;   // (WxHxlayers Lmips vkFORMAT)
        Image image;
        int id = -1;
        std::string stored;   // (held in `textures` (TextureCache) under this name; empty: the model's own image)
    };
    std::vector<Tex> textures_;
    int load_texture(Assets& assets, const std::string& name, LoadStats& st);
};

}  // namespace hr
