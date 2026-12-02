// Scene inputs: what a draw reads that the model's files do not give, the blocks and textures the engine fills in the
// game. Their layouts come from tools/dump/block_layouts.json, from which the build generates layouts.h (gen_layouts.py): no offset is written by
// hand here. BlankScene is a blank scene: the zoo's camera, one sun, a hemisphere ambient, no fog, no local lights, no
// shadows, no image-based light, the system textures as the notes' neutral 1x1 substitutes.
#pragma once

#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "bfsha.h"
#include "guest_objects.h"
#include "palette.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_Occluder.h"
#include "gsys/gsys_View.h"
#include "shadows.h"
#include "submesh_runs.h"

namespace hr {

struct LightSet;
struct Material;
struct Shape;
struct ShadowPort;

/// The material parameters game logic set on one model unit (the ModelUnit vfuncs +0x108..+0x178, as the mirror hands them
/// over): (material, the parameter's index in the material's shader parameters) -> the value's bytes
using MaterialParams = std::map<std::pair<uint32_t, uint32_t>, std::vector<uint8_t>>;

/// A camera: right-handed, looking from eye to target, +y up (the game's view space looks down -z: the shaders take
/// the view depth as -z)
struct Camera {
    float eye[3] = {0, 0, 5}, target[3] = {0, 0, 0}, up[3] = {0, 1, 0};
    float fovy = 0.7853982f, near = 0.1f, far = 1000.0f;
};
/// The camera that frames an axis-aligned box (world space) from a fixed direction, so that the box's corners fill
/// about `fill` of the frame's smaller side
Camera frame_box(const float lo[3], const float hi[3], float aspect, float fill = 0.8f, int view = 0);
/// A tight framing (the zoo's sheets): from frame_box's view 0 direction, the target moved to the middle of the points'
/// silhouette in the view plane, the distance the least at which every point (world xyz, n points) falls inside
/// `fill` of the frame in its limiting dimension; zoom > 1 moves closer still (the edges then crop)
Camera frame_points(const float* xyz, size_t n, float aspect, float fill = 0.9f, float zoom = 1.0f);
/// The directions frame_box looks from (view 0: from the front right, a little above; then from below, from behind,
/// from behind and below)
constexpr int kFrameViews = 4;

/// Where a world point lands, through the matrices BlankScene writes and the draw's viewport: pixel x (from the left),
/// y (from the top row of the presented image) and the window depth 0..1 (the vertex stage's -w..w converted)
/// The env cube's face camera (pass_env_cube_camera 0x8025e740): the sead LookAtCamera of pass_env_cube_face_table
/// 0x80ec4220 for the face (0..5: +X up +Y, -X up +Y, +Y up +Z, -Y up -Z, -Z up +Y, +Z up +Y) moved to the eye, fovy
/// pi/2 (0x3fc90fdb), the aspect 1 the caller gives, near / far
Camera cube_face_camera(int face, const float eye[3], float near, float far);
/// A face camera from its view matrix (row-major 3x4, the rows the camera's x, y and z axes, the column 3 -(row . eye):
/// env_cube_frame_setup's, hr/env_cube_port.h EnvCubeFaceCamera): the eye, looking along -z, up y; fovy pi/2
Camera cube_face_camera_from_view(const float view[12], float near, float far);
/// The camera's view (3x4) and projection (4x4), row-major, as BlankScene writes them into gsys_context m0
void camera_matrices(const Camera& c, float aspect, float view[12], float proj[16]);
void project_point(const Camera& c, uint32_t width, uint32_t height, const float p[3], float& x, float& y, float& depth);

struct FrameContext {
    uint32_t width = 0, height = 0;   // (the render target's)
    uint32_t frame = 0;
};
/// The draw a block is asked for
struct DrawContext {
    const std::string* model = nullptr;
    uint32_t shape = 0;
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // (object -> world, 3x4 rows)
    float world_offset[3] = {0, 0, 0};                         // (the shape block's member 5: world = world rows + it)
    float shape_seed = 0;                                      // (c4 +0x34, the instance's per-model random)
    const std::vector<float>* palette = nullptr;               // (the skeleton palette: 3x4 rows an entry)
    uint32_t material = 0;                                     // (the shape's material index in its model)
    uint32_t instance = 0;                                     // (the placed instance's index, and the draw's shape__material
    const std::string* label = nullptr;                        // label: a capture's per-draw values are looked up by them)
    const Material* res_material = nullptr;                    // (the shape's material in the model's file: the c5 writer's input)
    const Shape* res_shape = nullptr;                          // (the shape in the model's file: the c4 writer's input)
    const uint8_t* unit_block = nullptr;                       // (region G's c4 block on the port for this shape, 0x100 bytes:
    uint32_t unit_staging = 0;                                 //  +0x00..+0x34 and +0x40 + unit_staging bytes written; null: none)
    const std::vector<uint8_t>* unit_material = nullptr;       // (region G's c5 copy on the port for this shape's material: the
                                                               //  whole block as ubo_material_copy_write left it; null: none)
};

/// The inputs of scene_env_procedural_update 0x80494700 (gsys::UpdateSceneEnv, libs/include/gsys/gsys_Env.h) as game
/// logic and the engine hold them at the call's entry (phase 0, the main view), handed over: the engine-layout objects
/// (the scene, the model scene, the view and everything they point at, kept in `storage`), and the values of the
/// engine functions libs declares that return one. BlankScene::environment runs the update once on them and takes
/// c6 +0x1f0.. from the item (item + k is c6 +0x1f0 + k)
struct EnvHandover {
    gsys::RmScene* scene = nullptr;
    gsys::EnvUpdateArg arg;   // (the model scene and the view; phase 0)
    gsys::EnvUpdateGlobals globals;
    /// The objects the structs above point at (the filler allocates them with keep)
    std::vector<std::shared_ptr<void>> storage;
    template <class T>
    T* keep() {
        auto p = std::make_shared<T>();
        storage.push_back(p);
        return p.get();
    }
    /// Feeds, as the engine's updates leave them before the copies at 0x804947dc (fluid_update 0x8048b8a0:
    /// [scene+0xb68]+0x2860..+0x287f; water_surface_sim_update 0x8048d9a0: [scene+0xc58]+0x1c0..+0x1cf); unset, the
    /// images keep their entry bytes
    bool have_fluid = false, have_water = false;
    uint8_t fluid_2860[0x20] = {}, water_1c0[0x10] = {};
    /// The virtual calls' results, by object: the cast of a parameter object to a type (vfunc 0; the shadow caster's
    /// too), a GameBancParam's hash seed (vfunc +0x60), a table 2 object's ready count (vfunc +0x20), the release
    /// filter's answer for a resource, the caster's two floats (vfuncs +0x30, +0x20)
    std::map<std::pair<const void*, const agl::utl::ParameterTypeId*>, const void*> casts;
    std::map<const gsys::GameBancParam*, uint64_t> hash_seeds;
    std::map<const gsys::NamedFlagObject*, int32_t> table2_ready;
    std::map<const gsys::GameBancParamResource*, bool> release_filter;
    std::map<const gsys::EnvShadowCaster*, std::pair<float, float>> caster_f30_f20;
    /// util_hash_murmur64a_cstr 0x80689bf0 (not ported): (string, seed) -> the hash
    std::map<std::pair<std::string, uint64_t>, uint64_t> murmur64a;
    /// The present the hand-over was sent with (EB_ENV_UPDATE_IN, hr/env_port.h); -1: the hand path
    long long present = -1;
    /// More feeds (hr/env_port.cpp's definitions): the item's height map words scene_env_height_map_params 0x8048ea60
    /// writes (item +0x1a0..+0x1bf), and the volume fog's words the update reads as volume_fog_update 0x80491580
    /// leaves them; unset, they keep their entry bytes
    bool have_height_map = false, have_volume_fog = false;
    nn::util::Float4 height_map_param0{}, height_map_param1{};
    struct VolumeFogWords {
        float unk1168 = 0, unk116c = 0, unk1170 = 0, unk11a8 = 0, unk1258 = 0, unk125c = 0;
        uint8_t clearUnk49c = 0, clearSkyFogCopy10 = 0, unk1276 = 0;
    } volume_fog;
};

/// The neutral textures the renderer holds (1x1; readable as 2D, 2D array, cube and 3D)
/// (White (1,1,1,1) is the engine's White2D, Black (0,0,0,0) its Zero2D; BlackOpaque (0,0,0,1) Black2D; Gray (0.502, 0.502,
/// 0.502, 1) Gray2D; WaterVolume the RGBA32F WaterVolumeDataDummy (50000, 50000, 0, 0); the primitive textures gfx_system_init 0x831ddcc0 makes;
/// Depth0 a D32 depth of 0.0: the static depth shadow's coarse map while nothing draws it (the HF capture's #447, R32F
/// 4096x4096, "written never", every texel 0 (cube_tex447))
enum class Neutral : uint8_t { White, Black, FlatNormal, Depth1, BlackOpaque, Gray, WaterVolume, Depth0, Count };

/// The instance LOD choice's inputs that are not ours (docs/graphics/foliage.md "Recipe: the spruce trees' crowns",
/// f_836b82e0 with the owner the scene: its distance rule). The LOD table T is ours (the renderer computes it per
/// instance from files: model_lod_table_write 0x80516d50). STOPGAP(lod-table): a sample's captured words for the rest; the
/// owner object's words and the unit's Q words below (their writers are not read) (docs/graphics/zoo-inputs.md)
struct ModelLod {
    /// The owner's words S (handed over by the game): S+0xe20 (bit 22: the screen-size rule), S+0xe30 (bit 3: the start
    /// LOD), S+0xe36 (bits 4..7 by kind: LOD n), S+0xd84, +0xd88, +0xd8c, +0xd90; and ModelLodParam MaxLevelDistScale (its +0x50)
    uint32_t e20 = 0, e30 = 0, e36 = 0;
    float d84 = 0, d88 = 0, d8c = 0, d90 = 1, max_level_dist_scale = 1;
    /// The screen-size rule's owner words (docs/graphics/open-work.md "The screen-size path"): S+0x1510 (the height H
    /// unless Q+0x8a bit 7), S+0x1514, and S+0x1518 + 4·kind (kind < 4; else S+0x1518). have_screen false: not handed
    /// over, and a model the rule would take draws LOD 0
    bool have_screen = false;
    float s1510 = 0, s1514 = 0, s1518[4] = {};
    /// Per model (by its file's model name), the unit's Q words whose writers are not found: Q+0x38, +0x3c, the signed
    /// byte Q+0x84, the kind Q+0x87 (used when the files do not set it: GpuModel::LodWords) and Q+0x88 bit 5. The other
    /// Q words are ours, from files: Q+0x40 / +0x44 from the placement (Instance), Q+0x48, Q+0x88 bits 22 and 24 and the
    /// kind 3 from the bfres user data (GpuModel::LodWords)
    struct Row {
        int32_t q38 = 0, q3c = 0;
        int32_t q84 = -1, kind = 0;
        bool q88_bit5 = false;
    };
    std::map<std::string, Row> rows;
};

class SceneInputs {
public:
    virtual ~SceneInputs() = default;
    /// The bytes of uniform block `blk` that the engine writes (gsys_context, gsys_environment, gsys_scene_material,
    /// gsys_shape, ...) for a draw. out comes zeroed with the size block_size gave
    virtual void block(const UniformBlock& blk, const FrameContext& f, const DrawContext& d, std::vector<uint8_t>& out) = 0;
    /// The bytes the engine binds for a block (at least what the archive declares)
    virtual size_t block_size(const UniformBlock& blk) = 0;
    /// A storage buffer's bytes (out comes zeroed with the size storage_size gave)
    virtual void storage(const std::string& name, std::vector<uint8_t>& out) = 0;
    virtual size_t storage_size(const std::string& name) = 0;
    /// The texture a system sampler (gsys_*) reads
    virtual Neutral system_texture(const std::string& sampler) = 0;
    /// Or a real image the host put in the pools for it: its handle (image id | sampler id << 20); false: the neutral
    virtual bool system_handle(const std::string& sampler, uint32_t& handle) { return false; }
    /// The material block (gsys_material: the archive's defaults with the BFRES's params over them), changed in place
    /// for members the engine writes
    virtual void material(const UniformBlock& blk, const DrawContext& d, std::vector<uint8_t>& bytes) {}
    /// The camera's position (world), which orders translucent draws; false: none
    virtual bool eye(float out[3]) { return false; }
    /// The main view's camera record, what the per-view instance cull reads of it (libs/docs/gsys-culling.md;
    /// frustum_from_projection 0x80360a60 fills it): the view rows (C+0xa8, +0xb8, +0xc8: x, y, z, t), near
    /// +0x1c8, far +0x1cc, fovy +0x1d0 (radians), aspect +0x1d4
    struct ViewRecord {
        float view[12] = {};
        float near = 0, far = 0, fovy = 0, aspect = 0;
    };
    /// false: none (the renderer then culls no instance per view)
    virtual bool main_view(ViewRecord& out) const { return false; }
    /// The instance LOD choice's captured inputs (ModelLod); null: none, every instance draws LOD 0
    virtual const ModelLod* model_lod() const { return nullptr; }
    /// The submesh runs' inputs of the passes drawn for hr layer `layer`, hr/submesh_runs.h; null: not handed over
    /// (every shape is drawn whole). Each key is one render job's, by its camera slot and pass byte (PassSlot):
    /// kPassCullDepth the main view's depth prepass (slot 0, pass 2), kPassCullColour its colour pass (slot 0, pass 0),
    /// kPassCullCube the cube faces (slot 0, pass 7), 0..2 the cascades (slots 5..7, pass 8)
    static constexpr int kPassCullDepth = -1, kPassCullColour = -2, kPassCullCube = -3;
    virtual const PassCull* pass_cull(int layer) const { return nullptr; }
    /// N8: the layer's pass cull as hr's jobs computed it (job_record_port_culls), in place of the handed-over one
    virtual void take_pass_cull(int layer, const PassCull& pc) {}
    /// The render jobs' handed-over culls of the present (engine blocks 0x40000000 | pass byte << 16 | k << 8 | w21: the
    /// check values of hr's, job_record_port_culls); null: none handed over
    virtual const std::map<uint32_t, PassCull>* engine_job_culls() const { return nullptr; }
    /// The water-volume pass's list of the main view as water_volume_view_list_build 0x8034cea0 left it (engine-computed:
    /// its view test of each registered item, the items' slots): in list order, the hr instance of each model item, its
    /// index (w[item+8], + 0x40 when [item+0x18] is set: 0x8034d230), WaterFogType w[item+0x74] (int, stored as a float),
    /// CausticsRatio f[item+0x78] and flags h[item+0xd8] (0x40 or 0x80: the entry's third word 1.0); null: not handed
    /// over (every instance with water-volume shapes is drawn, numbered 0x40 + k)
    struct WaterItem {
        uint32_t instance = 0;
        uint32_t index = 0;
        int32_t fog_type = 0;
        float caustics = 1;
        uint16_t flags = 0;
        /// A plain item's (flags bit 3 clear, no unit) own rows item+0x20..+0x4f (3 x 4 floats, the world rows
        /// gsys::BuildWaterVolumeViewList takes) and its view-test sphere item+0x50..+0x5f (centre, radius)
        float rows[12] = {};
        float sphere[4] = {};
        /// A plain item's shape w[item+0x70]: the box passes draw it with water_box_primitive(shape) (0xb, 0xd; any other
        /// value: no box draw, pass_closest_surface 0x8029ad3c); ~0u: not handed over
        uint32_t shape = ~0u;
    };
    virtual const std::vector<WaterItem>* water_list() const { return nullptr; }
    /// water_volume_view_list_build 0x8034cea0's inputs at its entry for the main view (view 0), the call whose exit
    /// water_list() is (hr/water_port.h runs the port on them; water_list() is the check value). Requested, not yet
    /// handed over (work/handover/compare.md "water list inputs")
    struct WaterListInputs {
        long long present = -1;           // (the present of the hand-over, for the port check's log)
        uint8_t obj_flags = 0;            // b[obj+0x290]
        uint32_t view = 0;                // w1
        uint32_t view_count = 0;          // w[obj+8]
        int32_t capacity = 0;             // w[L+4], L = [obj+0x10] + 0xc8 · (w1 < view count ? w1 : 0)
        float side_planes[4][4] = {};     // x2 = F: +0x08..+0x47
        float view_columns[4][4] = {};    // F+0x108..+0x147
        float near_distance = 0, far_distance = 0;   // F+0x1c8, +0x1cc
        struct Item {                     // [[obj+0xc0] + 8 i], i < w[obj+0xb8], in array order
            uint32_t instance = ~0u;      // (the hr instance of the model [item+0xb8], as water_list maps it)
            uint64_t unit = 0;            // [item+0x18]
            uint32_t slot = 0;            // w[item+8]
            float world[12] = {};         // item+0x20..+0x4f
            float sphere[4] = {};         // item+0x50..+0x5f
            uint32_t shape = ~0u;         // w[item+0x70]
            int32_t fog_type = 0;         // w[item+0x74]
            float caustics = 1;           // f[item+0x78]
            uint16_t flags = 0;           // h[item+0xd8]
            // (flags bit 3: M = [item+0xb8], I = [item+0xc0])
            uint32_t model_view_mask = 0, model_view_result = 0;   // w[M+8], w[M+0xc]
            bool model_has_set = false;   // [M+0x48] != 0
            float model_sphere[4] = {};   // 16 bytes at [M+0x60]
            float model_world[12] = {};   // M's vfunc +0x78 (M, rows, 0) result: rows 0-2 (read at the exit: sp+0x60's
                                          // copy, i.e. the item's block rows 0-2; unported vfunc). CIRCULAR: the
                                          // port's output (the block) fed back as its input until vfunc +0x78 is
                                          // ported, so a model item's block rows 0-2 check nothing
            float inst_sphere[4] = {};    // 16 bytes at [I+0x28]
            float inst_matrix[12] = {};   // I+0x30..+0x5f
            float inst_scale[3] = {};     // I+0x60..+0x6b
            uint32_t inst_view_mask = 0;  // w[I+0x70]
            uint16_t inst_flags = 0;      // h[I+0x86]
            bool has_body = false;        // the physics body the volume last took its box from
            struct Body {
                int32_t kind = 0;         // the shape's
                float box[6] = {};        // the shape's, min and max
                float matrix[12] = {};
                bool has_actor = false;   // the model unit's
                float actor_translation[3] = {}, actor_rows[9] = {}, actor_box[6] = {};
            } body;
        };
        std::vector<Item> items;
        /// Check values at the exit: per listed item the 0x70 bytes of its block's current copy, member 0, and the
        /// table's 0x600 bytes (its current copy)
        std::vector<std::vector<uint8_t>> blocks;
        std::vector<uint8_t> table;
    };
    virtual const WaterListInputs* water_list_inputs() const { return nullptr; }
    /// The model setup ports' game-state inputs per live unit (engine block 0x21f00, model_mirror.c model_setup_rec;
    /// hr/port/model shape_item_create / shape_item_init / instance_setup_path_flags), kept from the unit's setup. The
    /// bfres user data is file data (not here)
    struct ModelSetupInputs {
        uint32_t instance = ~0u;           // (the hr instance of the unit; ~0: none)
        long long present = -1;            // (the present of the hand-over (block 0x21f00's), for the port check's log)
        uint64_t unit = 0;                 // (guest)
        bool init_seen = false;            // model_unit_init 0x8051c740 ran for it with the mirror on
        uint8_t view_lists = 0;            // b[R+0x1a], R the init record
        uint8_t unk_1b = 0;                // b[R+0x1b]
        bool has_instancing = false;       // [R+0x20] != 0
        int32_t inst_count = 0;            // its InstancingBlock w+0
        uint8_t inst_flags = 0, inst_unk6 = 0;   // b+4, b+6
        bool setup_seen = false;           // model_instance_setup reached its occluder fragment (0x80514dc0)
        uint32_t setup_190 = 0;            // w[setup+0x190]
        bool record_bit9_set = false;      // [sp+0x20] bit 0 after the material loop
        std::vector<uint16_t> record_flags;   // h[[Q+0x18] + 0xc i + 8], i < w[Q+0x10] (at most 64), Q = [[model+0x78]+0x18], there
        uint32_t scene_hash = 0;           // w[S+0x3dc], S = [[unit+0xd8]+0x60]: the overrides' key. S names the unit's owner
        std::string scene_name;            // (the C string at [S+0x3d0]: the owner's name, e.g. "Animal_Cucco", not the stage's)
        std::vector<uint8_t> entry_0d;     // per shape k (as shape_item_init 0x80511fd0 saw it): b[[unit+0x100] + 0x70 k + 0xd]
        /// model_instance_setup's step 4 and f_80513080 (libs gsys::SetupModelCascadeMasks and FinishModelInstanceSetup: the cascade masks and the
        /// pass bits), their inputs as at 0x80515028 (the block's start, after the material loop and the occluder flags;
        /// layouts libs gsys_ModelUnit.h). given false: not handed over
        struct CascadeSetup {
            bool given = false;
            uint8_t view_count = 0;            // b[unit+0xf0] (vfunc +0x228)
            bool env_cascades = false;         // [env+0xe20] bit 1
            // (q = [env+0xb30])
            uint8_t q_unk_20 = 0, q_flags_8a = 0;   // b[q+0x20], b[q+0x8a]
            uint32_t q_flags = 0;              // w[q+0x24]
            float q_min_extent[4] = {}, q_min_ratio[4] = {};   // f[q+0x28 + 0x14 k], f[q+0x2c + 0x14 k]
            float box[6] = {};                 // [x29-0x20]: the unit's vfunc +0x2f0 box (lo xyz, hi xyz)
            uint32_t info_flags = 0;           // w[Q+0x88], Q = [[unit+0x78]+0x18]
            bool sphere_override = false;      // [unit+0x60] != unit + 0x68
            float override_sphere[4] = {};     // its 16 bytes when set
            std::vector<float> shape_spheres;  // 4 per shape record k: [[unit+0x100] + 0x70 k + 0x38]: x, y, z, +0x10 r
            // (the material set [unit+0x38])
            uint8_t set_flags = 0;             // b[set+0x21]
            struct Material {
                uint32_t state = 0, flags = 0, pass_bits = 0;   // +0, +4, +8
                uint16_t pass_flags = 0;       // +0xe
                uint8_t state_class = 0, cascade_mask = 0;   // +0x10, +0x12
                uint32_t view_flag0 = 0;       // vfunc +0x238 (unit, k, 0, 0)'s w0 (model_cascade_mask_build's call)
                uint8_t res_15b = 0;           // b[[[material]+0x88]+0x15b] (f_80513080's far test)
                bool view_flag0_given = false; // the +0x238 call ran for it (model_cascade_mask_build's gates passed)
                bool view_params_given = false;   // its view parameters were taken (model_shape_pass_bits_build's join 0x8051f8e0)
            };
            std::vector<Material> materials;   // (w[set+0x1c])
            struct View {
                uint32_t flags = 0, pass_bits = 0;   // +0, +8
                uint8_t draw_flags = 0, cast_bits = 0;   // +4, +5
            };
            std::vector<View> views;           // (material k, view v at k view_count + v)
            // step 3's check value: the view entries' +4 / +5 / +8 as the setup itself leaves them (f_80513080's exit when
            // model_instance_setup calls it), same indexing as views (flags not taken: 0). The cull's prepare rebuilds the
            // entries on the set's rebuild flag, so views (read later) is not this output.
            uint8_t cascade_mask_any = 0;      // b[set+0x30] (set = [unit+0x38]), as read with the rest
            bool setup_output_given = false;
            std::vector<View> setup_output;
            std::vector<float> view_params;    // the view parameter (vfunc +0x190 or its inlined default) at k view_count + v
            std::vector<uint16_t> item_22;     // per shape item i: h[[[unit+0x158] + 8 i] + 0x22]
        } cascade;
        /// the same fields re-read at the compared present (model_mirror.c mc_send: the box and the call results the
        /// setup's), for telling a later change of the inputs from a port fault
        CascadeSetup cascade_now;
    };
    virtual const std::vector<ModelSetupInputs>* model_setup_inputs() const { return nullptr; }
    /// The guest objects the cull / shadow / effects ports read, raw by address, at the compared present (engine block
    /// 0x22100; hr/guest_objects.h), and cull_grid_occluder's inputs per view (0x22000 | view)
    virtual const GuestObjects* guest_objects() const { return nullptr; }
    /// The registration objects' copy of this present (N0: EB_GUEST_DELTA, Mirror::frame_objects; the registration tags,
    /// hr/guest_objects.h registration_tag): what the cull runs on at every present the snapshot is not taken
    virtual const GuestObjects* frame_objects() const { return nullptr; }
    virtual const std::map<uint32_t, GridDepthInputs>* grid_depth_inputs() const { return nullptr; }
    /// The primitive pass_closest_surface draws a plain water item with (engine block 0x20200, file-like: built once at
    /// the module's setup; work/handover/compare.md "Water Temple plain items"): the vertex object's attribute states
    /// (16 x 4 bytes, V+0xe44) and stream states (16 x 8, V+0xe88), its vertex buffers' bytes, the index bytes, their
    /// count, type (0 u8, 1 u16, 2 u32) and draw mode. Empty when not handed over
    struct WaterPrimitive {
        uint8_t attribs[0x40] = {};
        uint8_t streams[0x80] = {};
        std::vector<std::vector<uint8_t>> vertex;
        std::vector<uint8_t> index;
        uint32_t index_count = 0, index_type = 0, mode = 0;
    };
    virtual const WaterPrimitive* water_primitive() const { return nullptr; }
    /// The box passes' primitive of a plain item's shape (w[item+0x70] 0xb: V+0x110.. / X+0x768..; 0xd: V+0x6b0.. /
    /// X+0x2430.., pass_closest_surface 0x8029ad3c..0x8029af9c), as water_primitive; null when not handed over
    virtual const WaterPrimitive* water_box_primitive(uint32_t shape) const { return nullptr; }
    /// The local depth shadow pass's inputs as pass_local_shadow 0x80255be0 finds them (engine block 0x21700,
    /// model_mirror.c mirror_local_shadow; game state, work/handover/compare.md "Local depth shadows: handed over").
    /// Offsets are the engine's (libs/include/gsys/gsys_LocalShadow.h)
    struct LocalShadowInputs {
        long long present = -1;
        uint8_t renderer_state = 0;        // b[[a3+0xd08]+0x248] (0 also when [a3+0xd08] is null)
        int32_t renderer_variant = 0;      // w[[a3+0xd08]+0x268]
        uint32_t call_flags = 0;           // a6
        int32_t rotation = 0;              // w[[g_84cb4c38]]
        uint32_t graphics_9cc = 0;         // w[[[g_84ca2d60]]+0x9cc]
        uint8_t view_slot = 0;             // b[a2+8]
        int32_t light_count = 0;           // M+0xaa8
        uint8_t wind_on = 0;               // M+0xad4
        float wind_bias[2] = {};           // M+0xad8
        uint32_t pass_list_count = 0;      // M+0xb10
        float default_bias[2] = {};        // M+0xb4c
        uint8_t wind_mode = 0;             // M+0xbc8
        int32_t mode = 0;                  // M+0xc08
        uint32_t flags = 0;                // M+0xc0c
        int32_t lights_per_list_index = 0; // M+0xc60
        uint32_t variation_count = 0, option_count = 0;   // [[M+0xa50]+8] +0x18, +0x28
        uint16_t option_strides[16] = {};  // h[[obj+0x30] + 0x28k + 0x20]
        float inv_view[3][4] = {};         // [a2+0x18]+0x30..+0x5f
        float view[3][4] = {};             // a4+0x08..+0x37
        float near_z = 0, far_z = 0, fovy = 0, aspect = 0;   // a5+0x98, +0x9c, +0xa0, +0xb0
        uint64_t proj_slots[4] = {};       // [[a5]+0x20], +0x28, +0x30, +0x40 (guest; the inline getters when default)
        uint8_t target_info[3][0x68] = {}; // [a2+0x48], [a2+0xc0], [a2+0xc8] +0..+0x67 (size words at +0x40, +0x42, +0x4a)
        struct Light {
            int32_t index = 0;             // [E+8]
            uint64_t guest = 0;            // L = [E+0x10]
            std::vector<uint8_t> bytes;    // L+0x100..+0x86f (byte i is L+0x100+i)
        };
        std::vector<Light> lights;         // [M+0xab0] in list order
        struct PassListEntry {
            uint64_t view = 0;             // [M+0xb18 + 16i] (guest)
            uint8_t view_slot = 0, view_flags = 0;   // b[view+8], b[view+0xa]
            uint16_t view_element_flags = 0;         // h[view+0xc]
            float view_bias[2] = {};       // view+0x4d0, +0x4d4
            uint64_t queue = 0;            // [M+0xb18 + 16i + 8] (guest)
            uint32_t required_mask = 0, present_mask = 0, registered_mask = 0;   // queue +0x10, +0x14, +0x1c
            int32_t record_count = 0;      // +0x2c
            uint32_t key_record_limit = 0; // +0x30
            int32_t key_record_count = 0;  // +0x40
        };
        std::vector<PassListEntry> pass_list;
        std::vector<uint64_t> caster_models;      // [M+0xb38] (w[M+0xb30]) (guest)
        std::vector<uint32_t> caster_instances;   // hr's instance of each caster model (~0u: none)
    };
    /// hr's local shadow lists of the present (hr/local_shadow_port.cpp: libs gsys::SubmitModelShadowLists on the
    /// hand-over EB_LOCAL_SHADOW_LISTS_IN; empty when it did not run)
    struct LocalShadowLists {
        long long present = -1;
        struct ViewList {
            uint64_t queue = 0;              // the pass list entry's queue (guest)
            uint16_t view_slot = 0;          // the records' sub-index: the light's slot in the pass list's view
            std::vector<uint64_t> items;     // the shape items (guest), in record order
            std::vector<std::pair<uint64_t, uint16_t>> shapes;   // their model units (guest) and shapes
        };
        std::vector<ViewList> views;         // the light pass lists' records by view slot
        std::vector<uint64_t> caster_models, caster_items;   // the casters' models and the casters' queue's items (guest)
    };
    virtual const LocalShadowInputs* local_shadow() const { return nullptr; }
    /// What a local shadow is drawn with (hr/local_shadow_draw.h)
    struct LocalShadowDraw {
        float view[12] = {}, proj[16] = {}, view_proj[16] = {};   // the light's
        float bias_constant = 0, bias_slope = 0;
        uint32_t variation = 0;               // of the program local_depth_shadow
        bool write_shadow = false, write_ao = false;
        std::vector<uint8_t> block;           // the resolve's (gsys::LocalShadowBlock)
        std::vector<std::pair<uint64_t, uint16_t>> shapes;    // the casters: model unit (guest), shape
        std::vector<std::pair<uint32_t, uint16_t>> casters;   // of them, hr's instances
    };
    virtual const std::vector<LocalShadowDraw>* local_shadow_draws() const { return nullptr; }
    /// The effect system's per-frame state at the frame's first vfx_draw_list_build (engine block 0x21800,
    /// model_mirror.c mirror_vfx_state; game state, work/handover/compare.md "Effects: handed over"). The objects'
    /// bytes from +0 (libs nn::vfx EmitterSet / Emitter / Renderer offsets); pointers are guest
    struct VfxStateInputs {
        long long present = -1;
        uint64_t eset_group_mask = 0;          // [g_84ea2ea8]+0x1370
        uint32_t manager_flags = 0;            // +0x1378
        uint32_t method_enable = 0;            // +0x13ec
        uint32_t selector_1404 = 0, selector_1408 = 0;
        struct Renderer {
            uint64_t guest = 0;
            std::vector<uint8_t> bytes;        // +0..+0x21f
            uint32_t mesh_ready = 0;           // w[[r+0x1f0]]
            uint32_t sort_enabled = 0;         // w[[r+0x218]]
        };
        struct Emitter {
            uint64_t guest = 0;
            std::vector<uint8_t> bytes;        // +0..+0xd7
            uint8_t owner_ready = 0;           // b[[[em+0x88]+0x30]+0x88]
            std::vector<Renderer> renderers;   // [[em+0x50]][r], r < w[em+0x58]
        };
        struct Eset {
            uint64_t guest = 0;
            std::vector<uint8_t> bytes;        // +0..+0x37f
            float sort_offset = 0;             // f[[e+0x50]] (0 when null)
            uint8_t owner_ready = 0;           // b[[[e+0x378]+0x48]+0x60]
            std::vector<Emitter> emitters;     // [[e+0xf0]][k], k < w[e+0x20]
        };
        struct Group {
            int32_t begin = 0, end = 0;        // [sys+0x38] + 0xc g
            std::vector<Eset> esets;           // slots begin..end, the null ones with guest 0
        };
        std::vector<Group> groups;             // w[sys+0x28]
    };
    virtual const VfxStateInputs* vfx_state() const { return nullptr; }
    /// The foliage placement's game state at vegetation_mesh_placement 0x808833e0 (engine block 0x21b00, model_mirror.c
    /// mirror_foliage_state; work/handover/compare.md "Foliage state handed over")
    struct FoliageStateInputs {
        long long present = -1;
        uint32_t mode_word = 0;              // w[ctx+0x138] (masked & 0x1844 / & 0x1814 by the placement)
        uint32_t occlusion_index = 0;        // b3 = b[l6+0x1d3]
        uint64_t occlusion_record = 0;       // R = l6 + 0x90·b3 + 0x2d70 (guest), bound as "AglOcclusionDepthData"
        std::vector<uint8_t> occlusion_block;   // R's 0x90 bytes (cull_lists.c Block: cpu +0x18, size +0x40)
        std::vector<uint8_t> occlusion_bytes;   // the size bytes at R's cpu (empty: not readable)
        uint32_t fluid_gate = 0;             // b[F+0x30], F = [[[[g_84c9e740]]+0x1e8]+0xb68]: 1 = the fluid's own texture
        uint64_t fluid_texture = 0;          // T (guest): [F+0x80] + 0xe70 when the gate is 1, else [[[g_84ca2d50]]+0x18]
        uint32_t fluid_texture_id = ~0u;     // w[T+0x68], the texture pool id f_802a67c0 binds (-1: none)
        uint32_t fluid_sampler_id = 0xffff;  // h[T+0xf2]
        std::vector<uint8_t> fluid_texture_bytes;   // T's first 0x100 bytes
        /// The rest of what the foliage dispatches read (hr/port/foliage/README.md hand-over list), C = the culling
        /// context, F = [[g_84c9f2c8]], scn = [C+0x338]; read at cull_pass_calls_a's entry 0x80290f20 (dispatch_given false:
        /// not handed over, hr keeps its own tables)
        bool dispatch_given = false;
        uint16_t system_flags = 0;           // h[F+0x2b0]
        uint8_t system_141 = 0;              // b[F+0x141]
        uint8_t system_30 = 0;               // b[F+0x30]
        uint32_t scene_state = 0;            // w[scn+8] (ldapr)
        uint32_t grass_cut_off = 0;          // w[scn+0x10]
        uint8_t proj_shadow = 0;             // b[[C+0x2a0]+0x3e9]
        bool gather_item = false;            // f_80587b30(C+0x2ad0) returned an item at 0x80582c74 (the queue was not empty)
        uint32_t special_mode = 0x7fc00000;  // w[C+0x2aa0]
        bool has_stage = false;              // [C+0x2a90] != 0
        uint8_t disable_vfoc_impostor = 0;   // b[N+0x87], N the first node of [[C+0x2a90]+0x150]'s parent walk owning it (b[N+0xaa] bit 0)
        struct Unit {
            uint8_t flags = 0;               // b[R+8], R = scn+0x598 + set·0x90 + kind·0x48
            uint32_t enabled = 0;            // w[R+0x10]
            uint32_t count = 0;              // w[R+0x20]
        } units[2][2];                       // [set 0 dynamic / 1 files][kind 0 LowTree / 1 Ornament]
        struct Grid {
            uint8_t loaded = 0;              // b[G+8], G = scn+0x878 + u·0x130
            uint32_t cells = 0;              // w[G+0x14]
        } grids[6];
    };
    virtual const FoliageStateInputs* foliage_state() const { return nullptr; }
    /// The main view's sun shadow record F = [K+0xd60] + 0x15d0·view as cull_cpu_shapes' cascade test reads it
    /// (engine-computed: sun_shadow_cascade_setup 0x80733120, cascade_planes_build 0x80731c40; gsys_ModelViews.h
    /// SunShadow / ShadowContext / ShadowCascadePlanes): the sphere / box tests' pointers to member F+0x1d0 / +0x1d8 and
    /// F+0x1c0 / +0x1c8 (fn a guest code address when adj bit 0 is clear, else a vtable offset) and the guest functions
    /// they resolve to, F+0x250, F+0x2b0, F+0x388, K+0xd58, f[K+0xd88 + 8k] for k < min(F+0x250, 16), and the cascade
    /// records [F+0x390] + 0x628·k (k < min(F+0x388, 8)): plane count R+0x490 and planes R+0x494 (nx, ny, nz, d).
    /// null: not handed over
    struct SunShadowRecord {
        uint64_t sphere_fn = 0, box_fn = 0;
        int64_t sphere_adj = 0, box_adj = 0;
        uint64_t sphere_resolved = 0, box_resolved = 0;
        int32_t cascade_count = 0, unk_2b0 = 0;
        uint32_t planes_count = 0, shadow_count = 0;
        float skip_limit[16] = {};
        struct Planes {
            int32_t plane_count = 0;
            float planes[24][4] = {};
        };
        std::vector<Planes> records;
    };
    virtual const SunShadowRecord* sun_shadow_record() const { return nullptr; }
    /// The main view's sun shadow on the ports (shadow_port.h: the cascade ranges, the records' setup and refits from
    /// the view update's state, engine block 0x20600); null: not handed over or not run
    virtual const ShadowPort* sun_shadow_port() const { return nullptr; }
    /// The main view's occluder O = [V+0x818] parsed once from the engine's read-back; null: none
    virtual const struct ViewOccluder* engine_occluder() const { return nullptr; }
    /// The terrain's Ground stage as draw_deformable_model 0x80435bc0 reads it right after tera_view_mask_build
    /// 0x8043d720 (0x80436d10), for the pass drawn for hr layer `layer` (keys as pass_cull). Engine-computed
    /// (tera_ground_select and its post phases are pure functions of the eye, the file data and the residency). Pointers
    /// are guest addresses, resolved against the hand-over's own tables (hr/terrain_records.h draws it). null: not
    /// handed over (hr draws its own tile walk, hr/terrain.h)
    struct TerrainSelection {
        /// The pass's terrain draw ran at the compared present (its pass block 0x21100 | pass is that present's): false,
        /// the game drew no terrain in this layer (the handed-over stage is an earlier present's)
        bool pass_drawn = true;
        /// A record (TeraRecord 0x80 bytes) at guest address `guest`; its node +0x38 and main placement node +0x28
        /// are guest addresses of `nodes` (or 0), the neighbours +0x58 and +0x78 are not read
        struct Record {
            uint64_t guest = 0;
            uint8_t bytes[0x80] = {};
        };
        /// A seam (TeraSeam 0x20 bytes): record +0x08 and neighbour +0x10 are guest addresses of `records`
        struct Seam {
            uint8_t bytes[0x20] = {};
        };
        /// A node the texture entry walk reads (TeraNode): bits +0, parent +0x18 (a guest address of `nodes` or 0),
        /// resource_mask +0xc, and per present slot (in bit order) whether its resource counts as ready (f_8043cf20's
        /// test: ResourceFlag::kReady, or data with a state whose top two bits are clear)
        struct Node {
            uint64_t guest = 0, parent = 0;
            uint8_t bits = 0;
            uint32_t resource_mask = 0;
            std::vector<uint8_t> ready;
        };
        std::vector<Record> records;               // (stage +0xa0 / +0xa8, in list order)
        std::vector<Seam> seams_z, seams_x;        // (stage +0xb0 / +0xc0, in list order)
        std::vector<Node> nodes;
        std::vector<uint8_t> extra_slots;          // (per extra descriptor [[stage+0x438] + 8k], k < w[stage+0x434]: its slot byte +1)
        uint8_t post[0x3fc - 0x230] = {};          // (stage +0x230..+0x3fb: the LOD rows and the output block)
        uint32_t record_block_size = 0, seam_block_size = 0;   // (buffers +0x120 / +0x1a8: their size +0x40)
        /// tera_view_mask_build's record mask as the engine built it (bits 2i, 2i + 1 of record index i): the check value
        /// of hr's (hr/terrain_port.h), drawn only when hr's could not run. engine_mask_given false: not handed over
        std::vector<uint64_t> mask;
        bool engine_mask_given = false;
        long long present = -1;                    // (the present of the stage block, for the port checks' log)
        uint8_t pass = 0;                          // (ctx+0x39)
        uint8_t scene_flags_21 = 0;                // (b[[scene+0x3438]+0x21])
        /// The stage's TeraScene: tera_ground_select's x1 T (the select snapshot 0x21d00 | k, +8) and the tscb load's name
        /// for that object (tera_scene_load_tscb 0x80a34fa0's x4, hr_host_terrain_scene); empty when T matched no load
        uint64_t scene_guest = 0;
        std::string scene_path;
        /// The Ground drawer's texture slot inputs (draw_deformable_model 0x80436418, block 0x22e00 | pass, model_mirror.c
        /// mirror_tera_binds), the records of this stage and pass: per (material slot m, program) U's nine slot words
        /// w[U + 0x1284 + 0x24 m + 4k], the kind bytes b[[g_84ca7c40]], b[[g_84ca7c48]], b[[g_84ca7c38]] and per program
        /// sampler i (program + 8 + 0x18 i) its location word +0 and texture slot +0x10 (libs tera_GroundDraw.h
        /// steps 2..4); the drawer's texture list is select_in.descriptors
        struct Binds {
            uint64_t unit = 0, program = 0;        // (U, x8: guest)
            uint32_t m = 0;
            int32_t words[9] = {};
            uint8_t kind_c40 = 0, kind_c48 = 0, kind_c38 = 0;
            struct Sampler {
                uint32_t location = 0;
                uint8_t texture_slot = 0;
            };
            std::vector<Sampler> samplers;
        };
        std::vector<Binds> binds;
        bool cascades_disabled = false;            // ([[g_84ca7c50]] + 0x1e8 bit 0)
        uint32_t resolution = 0;                   // (mesh 0 vfunc +0x60)
        int32_t mesh_index_count[6] = {};          // (the meshes table's index counts (TeraGridMesh +0x28): the vertex total)
        /// tera_view_mask_build's inputs at its call (0x83a7437c, f_83a741c0; registers as libs
        /// tera::ViewMaskArgs): hr runs libs tera::ViewMaskBuild on hr's records with them, and `mask` is the check value.
        /// given false: not handed over (the engine's mask is drawn)
        struct MaskInputs {
            bool given = false;
            uint32_t tera_view = 0, camera_index = 0, mask_records = 0, deformable_group = 0;   // (w2, w3, w7, [sp+8])
            float far_override = -1;               // (s0)
            bool cascade_pass = false;             // (b[sp])
            uint8_t camera[0x270] = {};            // (x4's record: +0xd8 to_world .. +0x268 flags)
            bool occluder = false;                 // (x5 non-null: x5 is the main view's occluder, SceneInputs::engine_occluder)
            struct Deformable {
                uint8_t group = 0;                 // (+0x28)
                float height_lo = 0, height_hi = 0;   // (+0x68, +0x6c)
                uint32_t flags = 0;                // (+0x294)
            };
            std::vector<Deformable> deformables;   // (S+0x2d58's list in walk order; S+0x2d68 its count)
            /// [[[g_84eb0cf8]+0x68]+0x138], read on the cascade pass with camera 5..8 only
            uint8_t cascade_enabled_4e0 = 0, cascade_enabled_a40 = 0, cascade_flags_19f8 = 0;   // (settings [G2+0xae8])
            uint32_t cascade_view_mask = 0;        // (G2+0xe40)
            struct CascadeView {
                struct Cascade {
                    int32_t plane_count = 0;       // (+0x490)
                    float planes[24][4] = {};      // (+0x494)
                };
                std::vector<Cascade> cascades;     // (+0x388 count, +0x390)
            };
            std::vector<CascadeView> cascade_views;   // (G2+0xd58 count, +0xd60)
        } mask_in;
        /// tera_ground_select's inputs at its entry (0x807f75e0: x0 the stage S (the same S as the mask call's), x1 the
        /// scene, x2 the view context, w3, w4), for hr to run the port (libs tera_GroundSelect.h); records, seams
        /// and post above become its check values. Guest addresses stay as given (the check maps the port's pointers
        /// back to them). given false: not handed over
        struct SelectInputs {
            bool given = false;
            uint32_t stage_index = 0, frame_parity = 0;          // (w3, w4)
            // (the stage S)
            uint8_t stage_flags = 0, descriptor_id = 0;          // (+0x468, +0x420)
            std::vector<uint8_t> extra_ids;                      // (w[S+0x404] bytes at [S+0x408])
            int32_t record_count = 0, record_capacity = 0;       // (+0xa0 before the call, +0xa4)
            uint64_t records_guest = 0;                          // ([S+0xa8]: the record list's guest address)
            uint32_t pool_capacity = 0;                          // (+0xd0)
            uint64_t pool_guest = 0;                             // ([S+0xd8]: the record pool's guest address)
            std::vector<uint8_t> pool_flags;                     // (each pool record's +5 before the call (bits 4..7 kept))
            int32_t seam_z_count = 0, seam_x_count = 0;          // (+0xb0, +0xc0 before the call)
            int32_t seam_z_capacity = 0, seam_x_capacity = 0;    // (+0xb4, +0xc4)
            uint64_t seam_z_guest = 0, seam_x_guest = 0;         // ([S+0xb8], [S+0xc8])
            uint32_t seam_pool_capacity = 0;                     // (+0xe0)
            uint64_t seam_pool_guest = 0;                        // ([S+0xe8])
            uint8_t buffers[2][0x88] = {};                       // (+0x120, +0x1a8: TeraUniformBuffer; [+0x38]'s block
            uint64_t buffer_memory_address[2] = {};              //  +0x100 (TeraGpuMemoryBlock::address) here)
            uint32_t buffer_alignment[2] = {};                   // (each buffer's vfunc +0x28 result)
            /// The persistent work state [S+0xf0] (StageFlag::kHeapWork clear): its bucket store's page capacity (+0)
            /// and bucket count (+0x20), the two lists' capacities (+0x0c, +0x2c)
            uint32_t work_page_capacity = 0, work_bucket_count = 0;
            int32_t work_list_capacity[2] = {};
            uint8_t lod_ranges[0x88] = {};                       // (the stage vfunc +0x28's result: TeraLodRanges)
            // (the residency R = [S+0x418])
            uint8_t residency_flags = 0;                         // (+0x448)
            std::vector<uint64_t> bitset;                        // (the current bitset [R + 8 (flags >> 1 & 1)], words
                                                                 //  0 .. (max node id >> 5) + 1)
            std::vector<uint8_t> list_a_slots, list_b_slots;     // (each descriptor's +1 of [R+0x80] / [R+0x110])
            // (the scene T = x1)
            uint32_t scene_flags = 0;                            // (+0)
            uint8_t max_level = 0;                               // (+7)
            float root_x = 0, root_z = 0, root_size = 0, world_scale = 0, offset_x = 0, offset_z = 0;   // (+0x18 .. +0x38)
            float offset_y = 0;                                  // (+0x34: the scene's y offset; tera_scene_view_refresh 0x80a33ad0
                                                                 //  writes it to gsys_user0 +0x14 at 0x80a33e70)
            struct Descriptor {
                uint8_t id = 0, slot = 0;                        // (+0, +1)
                uint16_t texels = 0;                             // (+2)
                uint8_t border = 0;                              // (+4)
            };
            std::vector<Descriptor> descriptors;                 // ([T+0x88], w[T+0x80])
            Descriptor default_descriptor;                       // (g_84cac5c8)
            // (the view context x2)
            uint8_t view[0x30] = {};                             // ([ctx]: TeraViewParams)
            float eye[3] = {};                                   // (+8)
            uint32_t resolution = 0, record_base = 0;            // (+0x14, +0x18)
            /// The node tree from [T+8] (every node reachable through children)
            struct Resource {
                uint64_t guest = 0;
                uint32_t flags = 0, state = 0;                   // (+0x14, +0x18)
                bool data = false;                               // ([+8] non-null)
                int16_t height_lo = 0, height_hi = 0;            // (+0x1c, +0x1e)
                /// The height bounds (data +0x4d8 .. +0x6e0), for the resource of the stage's descriptor slot only: byte
                /// +0x4d8, +0x4d9, the 16 level headers (their texel pointers as given), and per level k (1 .. count - 1)
                /// the bytes from texels - bias (bias = +0x4d8 == 0 ? level 0's +0x08 : 0), dim_x · dim_z · stride long
                bool bounds = false;
                uint8_t bounds_head[0x208] = {};
                std::vector<std::vector<uint8_t>> texels;        // (level 0 empty)
            };
            struct Node {
                uint64_t guest = 0, parent = 0, children[4] = {};
                uint8_t bits = 0;                                // (+0)
                uint16_t id = 0;                                 // (+2)
                uint32_t resource_mask = 0;                      // (+0xc)
                std::vector<Resource> resources;                 // (the packed [+0x10] array, popcount(mask) long)
            };
            uint64_t root = 0;
            std::vector<Node> nodes;
        } select_in;
    };
    /// The layer's selections, one per terrain stage drawn in it (stage slot order)
    virtual const std::vector<TerrainSelection>* terrain_selection(int layer) const { return nullptr; }
    /// The sun's shadow (shadows.h) when the scene has one: the renderer then draws the depth prepass, the cascades and
    /// the mask (gsys_shadow_prepass); null: no shadow passes, the mask the neutral white
    virtual const SunShadow* sun_shadow() { return nullptr; }
    /// The static depth shadow (shadows.h) when the scene has one (and the sun's shadow): the
    /// renderer draws its maps once and the mask pass takes variation 51 (the map into the mask's A); null: none
    virtual const StaticShadow* static_shadow() { return nullptr; }
    /// SSAO (pass_ssao_chain 0x802a0590): the scene's gsys ModelSceneShadowParam `SSAO` struct (EnvSetParam `Shadow`). on: IsEnable
    /// with SsaoType 2 (Alchemy, the ssao_compute_detect chain); off or null, the mask's SSAO input stays white
    struct Ssao {
        bool on = false;
        float radius = 0, max_radius = 0, bias = 0, detect_intensity = 0, density = 0, ao_far = 0;
        uint32_t sample_pairs = 0, mip_bias = 0, num_mip_depth = 0, blur_num = 0;
        bool use_mip_depth = false, use_falloff = false;
        float power_exponent = 1;   // (ScalablePowerExponent: absent from the samples' files; 1 in both captures: agl's default, I)
    };
    virtual const Ssao* ssao_params() const { return nullptr; }
    /// The screen-space shadow (libs/docs/gsys-shadows.md): on when the map's
    /// GameBancParam SceneShadowSetting.IsEnableScreenSpaceShadow is set ($parent chain). The pass object's six
    /// parameters o+0x31c..+0x330 and the merge's Dynamic block words +0x10..+0x24 (cSsShadowFadeParam):
    /// STOPGAP(ss-shadow-params), HF's captured values; their writers are not read
    struct SsShadow {
        bool on = false;
        float ray = 0.02f;           // (o+0x31c)
        uint32_t samples = 16;       // (o+0x320)
        float thickness = 0.03f;     // (o+0x324)
        float bias = 1e-6f;          // (o+0x328)
        float start = 100, end = 3000;   // (o+0x32c, o+0x330: the effective depths)
        float fade[6] = {0.05f, 5, 1, 1, 1, 1};   // (the merge's Dynamic block +0x10..+0x24)
        float light[3] = {};   // (the main light's +0x198 ([scene+0x9a8]): the light's travel direction (C: the HF capture's block words)
    };
    virtual const SsShadow* ss_shadow() const { return nullptr; }
    /// The volume fog (the froxel chain f_802b22a0, the composite f_802a7380) when the scene has one: its SceneContext block's bytes (out
    /// comes zeroed, block_layouts.json volume_fog_scene_context's bound size); false: no froxel chain, no composite
    virtual bool volume_fog(const FrameContext& f, std::vector<uint8_t>& scene_context) { return false; }
    /// The agl sky's per-frame inputs: the dims block (c3, sky +0xb18), the main view
    /// set's atmosphere block (c4, set +0x480), sky_draw's view block, sky_analyze's light block (ambient.h) and the
    /// skybin's 256x32x16 RGBA16F part (sky +0x330, the bake's 3D LUT; 4 halves a texel, linear). The renderer then bakes
    /// the in-scatter LUT (pass_sky_lut), runs sky_analyze into gsys_user1 +0x30..+0x6c and draws the sky (sky_draw)
    struct Sky {
        uint8_t dims[0x90] = {}, atmosphere[0xf0] = {}, view[0xec] = {};
        float light[16] = {};
        const std::vector<uint16_t>* volume = nullptr;
    };
    virtual const Sky* sky() const { return nullptr; }
    /// The env cube: the face cameras' eye (entry +0x178), near / far (entry +0x184 /
    /// +0x188), and the cube sky [scene+0xca0]'s blocks: its atmosphere block (the main view's eye y,
    /// near and far, scene_env_procedural_update +0x32c) and one sky_draw view block per face (f_80279e10)
    struct EnvCube {
        float eye[3] = {};
        float near = 0.1f, far = 10000.0f;
        // (the cube cull camera's near / far: the view's +0x60 object that
        // cull_cpu_shapes 0x8009fb3c tests the instances' spheres against and f_80279e10 hands the cube sky: mgr+0x10 /
        // +0x14 when > 0 (f_8035d6a0 0x8035d988..0x8035da4c), else the unit's; mgr+0x10 = 0.1 (texdata_model_procedural
        // 0x80ddabdc), mgr+0x14 = 45 or 100 by the graphics mode (f_80ea2d60 0x80ea2d90))
        float cull_near = 0.1f, cull_far = 45.0f;
        bool sky = false;
        uint8_t sky_atmosphere[0xf0] = {}, sky_view[6][0xec] = {};
    };
    virtual const EnvCube* env_cube() const { return nullptr; }
    /// While the renderer draws a cube face: the face camera (fovy pi/2, aspect 1) that gsys_context is built from, in
    /// place of the frame's camera; null otherwise
    const Camera* face_camera = nullptr;
};

/// The environment block's player and wind words, env 0x230..0x2ac (blocks-environment.md "Recipe: the player and wind
/// words"; scene_env_procedural_update 0x80494700), as a sample captured them. `scene` is [G+0x1e8], G = [[g_84c9e740]]
struct PlayerWind {
    bool have = false;
    /// 0x230..0x238: G+0x29c..+0x2a4, the player object's +0x31c..+0x324 (f_832c4c40): actor state, a captured state input
    float player_position[3] = {};
    /// 0x23c: G+0x2a8, a PlayerGameParam word (player_param_env_words_set 0x80a634d0). STOPGAP(player-param-word): the
    /// capture's; the field's key name is not read
    float player_param = 0;
    /// 0x240..0x25c: [scene+0xb68] +0x2860..+0x287c. STOPGAP(env-b68-words): the capture's; their producer is not read
    float b68[8] = {};
    /// 0x260: the wind speed scene+0xdf8, eased per update toward W's vfunc +0x138 (f_803e9130): history state, a captured
    /// state input
    float wind_speed = 0;
    /// 0x264..0x26c: the wind direction scene+0xdec.. (W's vfunc +0x140). STOPGAP(wind-direction): the capture's; the
    /// vfunc's target is not read
    float wind_direction[3] = {};
    /// 0x2a0 / 0x2a4: scene+0xeb4 and it / 24. STOPGAP(env-eb4): the capture's; its writer is not read
    float eb4 = 0;
    /// 0x2a8: the wind clock scene+0xeb8, the sum of speed x step / 120 (mod 10000): history state, a captured state input
    float wind_clock = 0;
    /// 0x2ac: G+0x2ac (f_832c4c40's local sp+0x220). STOPGAP(player-g2ac): the capture's; its writers are not read
    float g2ac = 0;
};

class BlankScene final : public SceneInputs {
public:
    BlankScene();
    Camera camera;
    // (one sun: the world-space direction its light travels (env m5, from the WorldParam:
    // main_light_travel), its colour and intensity (before the exposure); the hemisphere ambient's sky and ground
    // colours. Set from a palette by apply
    float sun_travel[3] = {}, sun_color[3] = {}, sun_intensity = 1;
    float sky_ambient[3] = {}, ground_ambient[3] = {};
    float hemi_alpha[2] = {};   // (env 0x49c / 0x4ac: the hemisphere colours' alpha x their scale)
    /// The tonemap's scale before the tone curve and its bloom exponent (HdrComposeParam.cBaseParam .z k, .y p). STOPGAP(tonemap-kp):
    /// SageRoom's captured k = p = 1 (the Model shaders apply the exposure, not the tonemap)
    float exposure_k = 1, bloom_p = 1;
    /// The bloom mask's parameters (pass_bloom_stage 0x8027e6c0): the palette's BloomThreshold, BloomIntensity, BloomClampedLuminance
    float bloom_threshold = -0.4f, bloom_intensity = 0.15f, bloom_clamp = 10.0f;
    /// The exposure value EV (the palette's ExposureValue) and the adapted EV' (= EV: the zoo has no adaptation pass).
    /// exposure_env_set f_803e16a0: env 0x380 = 2^-EV, 0x384 = 2^-EV', 0x388 their ratio, 0x38c = EV'; the exposure record's
    /// +0x10..+0x2c = 2^-EV; the sun's intensity x 2^-EV'; c7 p_dynamic_exposure = min(EV'/18 + 1/9, 1)
    float ev = 0, ev_adapted = 0;
    /// The tonemap's colour matrix rows (HdrComposeParam cColorTransformRow0..2): the palette's white balance
    float tonemap_m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    /// The ambient probe. The exposure record (gsys_user1): +0x30..+0x6c the sky SH
    /// (sky_analyze, ambient.h: sky_sh[0] L0, [1] L1 y, [2] L1 z, [3] L1 x; zeros without a sky LUT), +0x80..+0x8c the
    /// probe cube's mean colour and luminance (zeros here: the renderer's cube_map_probe_analyze adds them on the GPU
    /// when it runs the env cube). The env words: 0x220 / 0x224 the
    /// palette's bounce scales, 0x440 = 0x444 = 1 (the SH ambient on, the diffuse cube off: every capture), 0x460 the
    /// palette's CubeMapAmbientColor, 0x610 = cube_lod (the game's probe cube's level count - 1)
    float sky_sh[4][3] = {};
    float cube_mean[4] = {};
    float bounce[2] = {1, 1};
    float cube_ambient[4] = {1, 1, 1, 1};
    float rain_exposure = 0, humidity_wet = 0;   // (the palette's RainExposureRate, HumidityWetRatio: env 0x370 / 0x374)
    float cube_lod = 7;
    /// The light set's entries scene_env_procedural_lights stores (blocks-environment.md "Recipe: the procedural struct's
    /// light set"): colour x intensity and the per-view direction. A light: rgba x intensity (the palette's intensity
    /// where it has one), its direction (view space when view, else world), have
    struct SetLight {
        bool have = false, view = false;
        float color[4] = {}, direction[3] = {};
    };
    /// [+0x10] dir_chara_sub (0x560 / 0x570), [+0x18] dir_chara_field_obj (0x540 / 0x550), [+0x20] dir_chara_item (0x580 /
    /// 0x590), [+0x28] dir_chara_item_sub (0x5a0 / 0x5b0), [+0x40] dir_add_spec (0x470 / 0x480, blended with the main light)
    SetLight light_sub, light_field_obj, light_item, light_item_sub, light_add_spec;
    /// The caustics words (env 0x4b0..0x4ec, scene_env_procedural_update): ModelSceneEnvParam's CausticsDir,
    /// CausticsFrameCycle, CausticsUVScale, CausticsColor, CausticsReflectionDir / FrameCycle / UVScale; the clock
    /// scene+0xd80 (history: a sample's) and the intensities [scene+0xe78] / [scene+0xe7c] (the palette's CausticsIntensity and
    /// CausticsReflectionIntensity)
    struct Caustics {
        bool have = false;
        float dir[3] = {}, cycle = 1, uv_scale = 0, color[4] = {}, refl_dir[3] = {}, refl_cycle = 1, refl_uv_scale = 0;
        float clock = 0, intensity = 0, refl_intensity = 0;
    } caustics;
    /// The world clock in seconds (W+0x864): env 0x770 = clock x (1 / 86400), the day fraction (scene_env_wm_apply 0x803dcf00)
    float day_clock = 43200;
    /// The words the game hands over (a sample's [env_words]): the 0x2d0 table (STOPGAP(env-2d0-table)) and W's words at
    /// 0x720..0x76c, 0x780..0x788, 0x790..0x7ac (STOPGAP(wm-env-words))
    bool have_env_words = false;
    float table_2d0[32] = {}, wm_a08[20] = {}, wm_b7c[3] = {}, wm_9e0[8] = {};
    /// The Sage Room capture's camera (reference_sage_room: m0 = m4 view, view-projection, projection, inverse view; m1
    /// depth scalars; m22) in place of `camera`'s matrices: the zoo's --scene, compared with that capture
    bool captured_camera = false;
    /// A sample's camera (the zoo's --scene with games/oot/zoo/samples/*.toml): m0 (and m4) as the game wrote it (view,
    /// view-projection, projection, inverse view: 56 floats), m22's matrices from it; `camera` must hold
    /// the same eye, fovy, near and far for the rest of c3 (m1, m22's scalars). look_at (env 0x230, when given) sets the
    /// sun shadow's focus as with the Sage Room capture when the sample has no captured focus
    bool sample_camera = false;
    float sample_m0[56] = {};
    bool sample_have_look_at = false;
    float sample_look_at[3] = {};
    /// A sample's captured shadow focus (SampleDesc::shadow_focus); NaN: none (the look-at rule)
    float sample_shadow_focus = std::numeric_limits<float>::quiet_NaN();
    /// c3 m3, the four clock phases t_i / P_i (blocks-camera.md "The m3 clocks"): a sample's captured ones (history
    /// state), else the clocks at their start (t = 0)
    float clocks[4] = {0, 0, 0, 0};
    /// The scene's four clocks as the game holds them (S+0x3bd8.., libs gsys::SceneClocks), handed over: c3 m3 is then
    /// written by job_scheduler's B693 (gsys::RenderPipeline::WriteViewClocks) from them, not from `clocks`
    bool have_clock_scene = false;
    gsys::SceneClocks clock_scene;
    /// The environment update's inputs, handed over (EnvHandover): c6 +0x210.. is then the port's item (item +0x20..); null: the hand
    /// path (the zoo). The mirror hands a new one over every present (EB_ENV_UPDATE_IN, hr/env_port.h). env_item: the item
    /// after the update ran (once per handover: the update advances its own history, the wind clock)
    std::shared_ptr<EnvHandover> env_handover;
    /// Engine-computed blocks (pure functions, taken until ported; docs/graphics/zoo-inputs.md "engine-computed"),
    /// handed over by the mirror (MirrorLighting::engine_blocks); empty: none. engine_c3: the main view's gsys_context
    /// copy as the engine left it (0x3500 bytes in HF), c3 offset 0 = byte 0; it matches the game's drawn c3 word for word
    /// apart from +0x940..+0x99c (the game drew 1 / 0 / 10000 / 1000 there: keep hr's own). engine_c6: the main view's
    /// environment item after scene_env_procedural_update 0x80494700, 0x8d0 bytes, item + k = c6 +0x1f0 + k for
    /// k >= 0x20 (item +0..+0x1f is the item's header, not c6: c6 +0x1f0..+0x20f stay hr's own)
    std::vector<uint8_t> engine_c3, engine_c6;
    /// N2: the main view's c3 camera members hr wrote from its own camera (hr/view_camera_port.h: m0, m1, m18, m22, m24,
    /// at their offsets in a copy of engine_c3's size); empty: none. They replace engine_c3's
    std::vector<uint8_t> view_camera_c3;
    /// c3's m23 from hr's occluder build (hr/cull_port.h BuiltOccluder::grid of view 0), when it equals the engine's
    /// staging up to rounding; null: m23 as without it
    std::shared_ptr<const gsys::DepthGridStaging> view_depth_grid;
    /// The other views' c3 as the engine left them, by the view element's b[E+8] (the main view is 0: engine_c3), with
    /// the main view's lag (engine block 0x21a00 | b[E+8], model_mirror.c c3_block); the cascades' among them
    std::map<uint32_t, std::vector<uint8_t>> engine_c3_view;
    /// The view slots' own context copies ([P+0x18] + 0x480 k, the render jobs' view index k; the cascade cameras 5..7
    /// among them), the newest held at or before the present (engine block 0x23200 | k, model_mirror.c
    /// mirror_view_slot_c3): check values for the views' context blocks, not inputs
    std::map<uint32_t, std::vector<uint8_t>> engine_view_slot_c3;
    /// The grid c3's m23 (+0xc10..) gets from this frame's occluder build, per view: job_calc_runner's staging (0x2420
    /// bytes, gsys_Occluder.h DepthGridStaging) at depth_grid_camera_write, at the present, taken only when
    /// tied to the build of blocks 0x22000 / 0x22f00 (engine block 0x23300 | view, model_mirror.c mirror_grid_m23): a
    /// check value
    std::map<uint32_t, std::vector<uint8_t>> engine_grid_m23;
    /// The submesh runs' inputs per hr layer (SceneInputs::pass_cull), handed over; none: shapes are drawn whole
    std::map<int, PassCull> pass_culls;
    /// The main view's sun shadow record (SceneInputs::sun_shadow_record), handed over when sun_shadow_given
    SunShadowRecord sun_shadow_rec;
    bool sun_shadow_given = false;
    const SunShadowRecord* sun_shadow_record() const override { return sun_shadow_given ? &sun_shadow_rec : nullptr; }
    /// The main view's sun shadow on the ports (SceneInputs::sun_shadow_port)
    std::shared_ptr<ShadowPort> shadow_port;
    const ShadowPort* sun_shadow_port() const override { return shadow_port.get(); }
    /// The water list port's inputs (SceneInputs::water_list_inputs), handed over when water_list_in_given
    WaterListInputs water_list_in;
    bool water_list_in_given = false;
    const WaterListInputs* water_list_inputs() const override { return water_list_in_given ? &water_list_in : nullptr; }
    std::vector<ModelSetupInputs> model_setup_in;
    bool model_setup_given = false;
    const std::vector<ModelSetupInputs>* model_setup_inputs() const override { return model_setup_given ? &model_setup_in : nullptr; }
    GuestObjects guest_objs;
    const GuestObjects* guest_objects() const override { return guest_objs.ranges.empty() ? nullptr : &guest_objs; }
    const GuestObjects* frame_objs = nullptr;   // (the job's copy; valid while the scene is)
    const GuestObjects* frame_objects() const override { return frame_objs && !frame_objs->ranges.empty() ? frame_objs : nullptr; }
    std::map<uint32_t, GridDepthInputs> grid_depth_in;
    std::map<uint32_t, GridDepthOut> grid_depth_out;   // (O after the build per view, 0x22f00 | view)
    const std::map<uint32_t, GridDepthInputs>* grid_depth_inputs() const override { return grid_depth_in.empty() ? nullptr : &grid_depth_in; }
    WaterPrimitive water_prim;
    const WaterPrimitive* water_primitive() const override { return water_prim.index.empty() ? nullptr : &water_prim; }
    std::map<uint32_t, WaterPrimitive> water_box_prims;   // (by shape, SceneInputs::water_box_primitive)
    const WaterPrimitive* water_box_primitive(uint32_t shape) const override {
        const auto it = water_box_prims.find(shape);
        return it == water_box_prims.end() || it->second.index.empty() ? nullptr : &it->second;
    }
    LocalShadowInputs local_shadow_in;
    const LocalShadowInputs* local_shadow() const override { return local_shadow_in.present < 0 ? nullptr : &local_shadow_in; }
    std::vector<LocalShadowDraw> local_shadow_draw_list;
    const std::vector<LocalShadowDraw>* local_shadow_draws() const override { return &local_shadow_draw_list; }
    LocalShadowLists local_shadow_lists;   // (hr's, hr/local_shadow_port.cpp)
    VfxStateInputs vfx_state_in;
    const VfxStateInputs* vfx_state() const override { return vfx_state_in.present < 0 ? nullptr : &vfx_state_in; }
    FoliageStateInputs foliage_state_in;
    const FoliageStateInputs* foliage_state() const override { return foliage_state_in.present < 0 ? nullptr : &foliage_state_in; }
    const PassCull* pass_cull(int layer) const override {
        const auto it = pass_culls.find(layer);
        return it == pass_culls.end() ? nullptr : &it->second;
    }
    void take_pass_cull(int layer, const PassCull& pc) override { pass_culls[layer] = pc; }
    std::map<uint32_t, PassCull> job_culls;   // (by block key; the present's)
    const std::map<uint32_t, PassCull>* engine_job_culls() const override { return job_culls.empty() ? nullptr : &job_culls; }
    /// The main view's occluder (engine_occluder), parsed once when handed over
    std::shared_ptr<ViewOccluder> engine_o818;
    /// The terrain's Ground stage per hr layer (SceneInputs::terrain_selection), handed over
    std::map<int, std::vector<TerrainSelection>> terrain_selections;
    const std::vector<TerrainSelection>* terrain_selection(int layer) const override {
        const auto it = terrain_selections.find(layer);
        return it == terrain_selections.end() ? nullptr : &it->second;
    }
    mutable std::vector<uint8_t> env_item;
    /// The handover env_item was computed from (the update runs once per handover: each present's is new)
    mutable const EnvHandover* env_item_from = nullptr;
    mutable long long env_item_present = -1, env_item_checked = -2;
    /// A sample's player and wind words (env 0x230..0x2ac); without them, the procedural struct's defaults (0)
    PlayerWind player_wind;
    /// An A/B test (--captured-env): the Sage Room capture's environment words 0..0x83f (all reference_sage_room
    /// holds) and its c7 words in place of the computed ones; the frame then shows what the remaining inputs (textures)
    /// account for
    bool captured_env = false;
    /// The main view's camera record (SceneInputs::main_view): a sample's, as the game's camera held it; unset: none
    bool have_view_record = false;
    ViewRecord view_record;
    /// A sample's instance LOD inputs (SceneInputs::model_lod); unset: none
    bool have_model_lod = false;
    ModelLod lod;
    /// The palette's values (palette_scene) in place of the defaults
    void apply(const PaletteScene& p);
    /// The light set's entries from its files (read_light_set) and the palette's intensities: each light's colour rgba x
    /// intensity, the palette's intensity in place of the object's where it has one (STOPGAP(light-palette-intensity)).
    /// Returns a one-line summary
    std::string apply_lights(const LightSet& ls, const PaletteScene& p);
    /// Substitution tests against a capture (the zoo's --captured-systex / --captured-shape / --captured-material): the
    /// system textures by sampler name (handles of images the host loaded), and per draw (instance, label) the game's
    /// c4 bytes and c5 bytes of the matched draw. captured_shape puts the c4 words in but for the storage-lookup words
    /// +0x84 / +0x88 (the zoo's storage buffers do not hold the game's records); captured_material puts in the three c5
    /// members the engine writes (gsys_material_id, p_world_wind_affect_ratio, p_stop_effect_color_scale)
    std::map<std::string, uint32_t> systex_handles;
    /// The zoo's --captured-storage: storage buffers by name with a capture's bytes in place of the zoo's
    std::map<std::string, std::vector<uint8_t>> captured_storage;
    struct CapturedDraw {
        std::vector<uint8_t> c4, c5;
    };
    std::map<std::pair<uint32_t, std::string>, CapturedDraw> captured_draws;
    bool captured_shape = false, captured_material = false;
    /// The map's baked lighting (bake.h): per placed instance its c4 words +0x84 / +0x88, for which the draw's material
    /// index goes into c5 gsys_material_id; and gsys_user2's records
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> bake_words;
    /// Per placed instance, the material parameters game logic set on its unit (MaterialParams): the c5 writer
    /// (libs nn::g3d) takes the file's values with these over them
    std::map<uint32_t, MaterialParams> material_params;
    std::vector<uint8_t> bake_records;
    uint8_t probe_table[0x40] = {};   // (gsys_user5: the light probes' five pointers (probes.h); zeros: none)
    /// The sun's shadow (shadows.h): set by prepare_shadow (the zoo's --scene; --no-shadows leaves it off), from the
    /// camera (the captured one with captured_camera) and the sun's travel; shadow_focus the focus distance it took
    bool shadows = false;
    SunShadow shadow;
    /// ubo_shadow_cascade_write's cascade words on the ports (hr/shadow_port.h ShadowPort::words: m25's order, 0x128
    /// bytes): written into c3's m7, m8, m9 and m25 over engine-c3 when set
    bool shadow_words_on = false;
    float shadow_words[0x128 / 4] = {};
    /// hr::port_check of words in shadow_words' order against engine-c3's m7, m8, m9 and m25 (nothing without engine-c3)
    void shadow_words_port_check(const float* words, long long present) const;
    // (env 0x3e0..0x3ec, scene_env_procedural_update f_80494700: the Model FS's fades, f0 = the sun mask's fade-out from [0] to [1], f1 = the
    // bake's fade-in from [2] to [3] (view distance). The static depth shadow's gate set (GameBancParam
    // IsEnableStaticDepthShadow): ModelSceneEnvParam BakeShadowStartDist, StaticDepthShadowEndDist twice (10, 20);
    // clear: (0, 1e-7) twice, every fragment past both fades. (block_layouts.json: sun_shadow_fade_* / bake_shadow_fade_*)
    float shadow_fade[4] = {0, 1e-7f, 0, 1e-7f};
    /// env 0x3c8 / 0x3cc (scene_env_procedural_update 0x80498364..0x804983a4, whenever the SSAO object exists): max(X -
    /// SsaoDistDampWidth, 0), max(X, 0.01), X = [[scene+0xcf8]+0x528] (STOPGAP(static-fade-words)). Unset (no scene): 1e30, 0
    float ssao_fade[2] = {1e30f, 0};
    /// env 0x3d0 / 0x3d4 (0x804985c8 / 0x804985d4): GameBancParam SceneShadowSetting CloudShadowFadeInStart, 1 /
    /// CloudShadowFadeInRange (the class defaults 0 / 0 when no file of the chain sets them). Unset (no scene): 1e30, 0
    float cloud_fade[2] = {1e30f, 0};
    /// env 0x408 / 0x40c (0x804983a8..0x804983cc): [scene+0xe20] bits 41 / 40 as 1 or 0 (STOPGAP(scene-e20-bits): their
    /// setters are untraced; a sample's captured words, else 0). 0x408 gates the water surface FS's own cascade lookup, 0x40c
    /// the clustered light loop
    float e20_bit41 = 0, e20_bit40 = 0;
    float shadow_focus = 0;
    /// The static depth shadow (StaticShadow): set by the zoo's --scene when GameBancParam enables it and gives its box
    /// (--no-static-shadow leaves it off); only with `shadows`. c3 0x3170 and env 0x3c8 / 0x3cc, 0x3f0..0x404 then hold its words
    bool static_on = false;
    StaticShadow statics;
    /// The projection shadows A and B (gsys_projection0 / 1, ubo_projection_tex_write 0x80426710): per item its world ->
    /// (u, v, w) rows (projector_tex_rows) and its weight (c3 m6.x / m6.y); the host binds the textures (systex_handles).
    /// An item off keeps the identity rows and weight 1 (ubo_shadow_cascade_write 0x80425950 step 3)
    bool proj_a_on = false, proj_b_on = false;
    float proj_a_world[12] = {}, proj_a_weight = 0;
    float proj_b_world[12] = {}, proj_b_weight = 0;
    /// SSAO's parameters (SceneInputs::Ssao), set by the zoo's --scene
    Ssao ssao;
    const Ssao* ssao_params() const override { return &ssao; }
    /// The screen-space shadow (SceneInputs::SsShadow), set by the zoo's --scene from the map
    SsShadow ss;
    mutable SsShadow ss_out;
    const SsShadow* ss_shadow() const override {
        if (!ss.on) return nullptr;
        ss_out = ss;
        for (int k = 0; k < 3; k++) ss_out.light[k] = sun_travel[k];
        return &ss_out;
    }
    /// The sky's inputs (SceneInputs::Sky), set by the zoo's --scene from the SkyParam, the skybin, the palette and the
    /// camera; off: no sky passes, the sky SH stays sky_sh
    bool sky_on = false;
    Sky sky_in;
    EnvCube cube_in;
    bool cube_on = false;
    const EnvCube* env_cube() const override { return cube_on ? &cube_in : nullptr; }
    /// The env cube's eye (entry +0x178, I: the look-at point; scene_inputs.cpp)
    void cube_eye(float out[3]) const;
    const Sky* sky() const override { return sky_on ? &sky_in : nullptr; }
    /// shadows on, the setup computed (call after apply and the camera's choice); aspect: the target's
    void prepare_shadow(float aspect);

    /// The volume fog (VolumeFogScene from the palette and the WorldParam; the zoo's --no-volume-fog leaves it off): the
    /// froxel chain's SceneContext and the environment block's fog words (+0x5e0..+0x60c, the sky fog +0x640..+0x68c)
    bool volume_fog_on = false;
    VolumeFogScene fog;
    /// The fog's run-time state (volume_fog_update 0x80491580: what earlier frames summed; STOPGAP(fog-state): a sample's
    /// [volume_fog], else a first frame's): +0x188 the clock (fog +0xc88), +0x1c4 the frame (+0xc8c), +0x1f0 the wind
    /// (+0x1198), +0x18c this frame's slice power (+0x11a8; the constant one when the WorldParam fixes it), +0x1ac the
    /// previous frame's (+0x11ac)
    struct FogState {
        float clock = 0, wind[3] = {}, zpow = 1, zpow_last = 1;
        uint32_t frame = 0;
    } fog_state;
    /// The VolumeFogArea records, sorted as volume_fog_update sorts them (at most 32)
    std::vector<VolumeFogRecord> fog_areas;
    /// The height map's words (scene_env_height_map_params_b 0x8048f4e0: the layer the player's height picks), zeros
    /// without one: env 0x390 / 0x3a0 (cHeightMapParam0 / 1) and the volume fog's +0x1d0 / +0x1e0
    float fog_height_map[8] = {};
    /// The sky fog words (sky_fog_words; set by the zoo's --scene): the procedural item's +0x600..+0x64c at env
    /// 0x7f0..0x83c and their copy at env 0x640..0x68c, written whatever the volume fog does (as the game does)
    bool sky_fog_on = false;
    float sky_fog_item[20] = {}, sky_fog_env[20] = {};

    void block(const UniformBlock& blk, const FrameContext& f, const DrawContext& d, std::vector<uint8_t>& out) override;
    bool volume_fog(const FrameContext& f, std::vector<uint8_t>& scene_context) override;
    size_t block_size(const UniformBlock& blk) override;
    void storage(const std::string& name, std::vector<uint8_t>& out) override;
    size_t storage_size(const std::string& name) override;
    Neutral system_texture(const std::string& sampler) override;
    bool system_handle(const std::string& sampler, uint32_t& handle) override;
    void material(const UniformBlock& blk, const DrawContext& d, std::vector<uint8_t>& bytes) override;
    bool eye(float out[3]) override;
    bool main_view(ViewRecord& out) const override {
        if (have_view_record) out = view_record;
        return have_view_record;
    }
    const ModelLod* model_lod() const override { return have_model_lod ? &lod : nullptr; }
    const ViewOccluder* engine_occluder() const override { return engine_o818.get(); }
    const SunShadow* sun_shadow() override { return shadows ? &shadow : nullptr; }
    const StaticShadow* static_shadow() override { return shadows && static_on ? &statics : nullptr; }

private:
    void context(const FrameContext& f, std::vector<uint8_t>& out) const;
    void environment(std::vector<uint8_t>& out) const;
};

/// The Sage Room capture's camera (reference_sage_room m0, m1): its view (3x4), projection (4x4), eye (the inverse view's
/// translation) and near / far
void sage_capture_camera(float view[12], float proj[16], float eye[3], float near_far[2]);

/// The self-test of the palette chain: SageRoom's palette through palette_scene and BlankScene, against the Sage Room
/// capture's words (reference_sage_room): the tonemap matrix, the sun's intensity and colour (env 0x04c..0x06c), the
/// exposure words (0x380..0x38c), the exposure record (+0x10..+0x2c) and c7 p_dynamic_exposure, each within 1e-5.
/// False: a word differs, or the palette did not load (report says which)
bool palette_selftest(const Romfs& romfs, std::string& report);

}  // namespace hr
