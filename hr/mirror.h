// The model mirror (docs/graphics/injection.md "B1 stage 1: the model mirror"): hr's own record of the models game logic
// has created, which of them are shown, and the state game logic handed them. A host feeds it from the seam where
// game logic meets the graphics engine (the game's model groups and ModelUnits); hr then decides everything below
// that (culling, LOD, lists, blocks, passes) itself. The mirror holds plain values only: the ids are the host's
// opaque handles (in the game, the objects' guest addresses), and nothing here reads the host's memory.
//
// Lifetime comes from creation and registration (model_created .. group_destroyed). Per-frame state comes from the
// calls game logic makes on the model object (model_call: the ModelUnit interface's setters), so the same calls can
// later fill hr's own implementation of that interface. The group snapshot (frame_begin .. frame_end) and the
// check_* calls are a cross-check only: at the host's frame fence, the engine's fields must equal the calls' state.
//
// Thread safety: every member may be called from any thread. Lifetime events arrive on the game's loader and actor
// threads and the main thread; calls arrive on the actor executors concurrently (each model's state behind one of
// kShards locks); a frame's snapshot arrives between frame_begin and frame_end on the thread at the fence.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <mutex>
#include <string>
#include <vector>

#include "guest_objects.h"
#include "palette.h"
#include "sky.h"

namespace hr {

/// One placement of a mirrored model in the frame: its world 3x4 (rows; translation at [3], [7], [11]), scale included
struct MirrorPlacement {
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
};

/// A model (the game's ModelUnit) as the frame's state left it
struct MirrorModel {
    uint64_t id = 0;            // (the host's handle)
    uint64_t group = 0;         // (the group whose node holds it; 0: none seen)
    std::string name;           // (the model resource's name; "" when the host could not name it)
    uint64_t impl = 0;          // (which implementation of the model interface the host made it with: its class id)
    uint32_t node = 0;          // (its index in the group's nodes)
    uint16_t parent = 0xffff;   // (the parent node's index; 0xffff: a root of the group)
    uint16_t parent_bone = 0xffff;
    uint8_t node_flags = 0;     // (the group's per-node flags, as the host reads them)
    int32_t scene_id = -1;      // (the scene the model says it is in; -1: none)
    uint32_t shape_bits[4] = {~0u, ~0u, ~0u, ~0u};   // (shape visibility, shapes 0..127, as game logic set it)
    uint32_t bone_bits[8] = {~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u};   // (bone visibility, bones 0..255)
    uint16_t unit_flags = 0;    // (the engine's own flags of the model, as the host reads them: a cross-check input)
    bool placed_by_group = false;   // (the group hands it its matrix: world below is the group's matrix x scale)
    bool instanced = false;     // (it draws at instances, not at world)
    MirrorPlacement world;      // (when placed_by_group and not instanced)
    std::vector<MirrorPlacement> instances;   // (the live instances, when instanced)
    uint32_t instance_slots = 0;              // (the instance set's size, live or not)
};

/// A frame's state of one shown group, as the host read it at its snapshot point
struct MirrorGroupState {
    uint64_t id = 0, scene = 0;
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    float scale[3] = {1, 1, 1};
    bool custom_placement = false;   // (the group places its nodes itself: its world is not theirs)
    std::vector<MirrorModel> models;
};

/// The ModelUnit interface's setters, by their vtable offset (docs/graphics/injection.md "1b: the calls"). The offset
/// is the interface's own name for the call: hr's implementation of the interface answers the same slots.
enum MirrorSlot : uint32_t {
    kBoneLocal = 0x50,          // (bone, 3x4 rows, scale)
    kBoneLocalMatrix = 0x58,    // (bone, 3x4 rows)
    kBoneLocalScale = 0x60,     // (bone, scale)
    kBoneWorld = 0x70,          // (bone, 3x4 rows): the bone's world matrix, written directly
    kBoneWorldWrite = 0x80,     // (bone): the caller is handed the bone's world matrix to write
    kBoneVisible = 0x90,        // (bone, on)
    kBoneReset = 0xb8,          // (bone): back to the bind pose
    kMaterialVisible = 0xf8,    // (material, index, on)
    kParamU32 = 0x108, kParamInt = 0x118, kParamFloat = 0x128, kParamVec2 = 0x138, kParamVec3 = 0x148,
    kParamVec4 = 0x158, kParamVec4b = 0x168, kParamVec3b = 0x178, kParamSrt = 0x188, kParamFloatAt = 0x198,
    kMaterialReset = 0x1a0,     // (material): parameters back to the resource's
    kMaterialCopy = 0x1a8,      // (material, from model, from material)
    kShapeVisible = 0x1c8,      // (shape, on)
    kWorld = 0x298,             // (3x4 rows, scale)
};

/// One call of a setter: the slot, its index arguments, and its values (matrix rows, then scale; or a parameter's words)
struct MirrorCall {
    uint32_t slot = 0;
    uint32_t a = 0, b = 0;      // (bone, material or shape; the parameter index or the on flag)
    uint64_t other = 0;         // (kMaterialCopy: the source model)
    uint32_t nvalues = 0;
    float values[15] = {};
};

/// A model's state as the calls left it: only what a call set (nothing else is known from calls)
struct MirrorCallState {
    bool has_world = false;
    float world[12] = {}, world_scale[3] = {};
    struct Bone {
        bool has_matrix = false, has_scale = false, has_world = false;
        float matrix[12] = {}, scale[3] = {}, world[12] = {};
        // (the record's flag bits 23-27 as the calls left them: the pose writers set them, the local setters clear 24-27;
        // bits 24 and 25 both set: no scale, 26 and 27 both set: an identity local (the world pass))
        bool has_flags = false;
        uint32_t flags = 0;
        uint64_t poses = 0;   // (records the pose writers handed over)
        uint32_t world_writes = 0, resets = 0;
    };
    std::map<uint32_t, Bone> bones;
    std::map<uint32_t, bool> bone_visible, shape_visible;
    std::map<uint64_t, bool> material_visible;               // (material << 32 | index)
    std::map<uint64_t, std::vector<float>> params;           // (slot << 48 | material << 24 | index)
    std::map<uint32_t, uint64_t> calls;                      // (per slot)
    bool grouped = false;                                    // (it has joined a group)
    uint64_t world_before_group = 0;                         // (kWorld calls before it joined a group)
    /// An instance game logic handed over (an instanced model draws at these, not at world)
    struct Instance {
        uint64_t record = 0;   // (the host's handle of the instance's record)
        float world[12] = {}, scale[3] = {};
        uint16_t flags = 0;    // (bit 0: drawn)
    };
    std::vector<Instance> instances, pending;               // (the last complete set; the set being handed over)
    uint64_t instance_sets = 0;                              // (sets handed over)
};

/// A camera as game logic hands it over (docs/graphics/injection.md "The camera handover"): the view it computed from
/// its eye, target and up, and its projection's parameters. hr builds its own projection matrix from these
struct MirrorCamera {
    uint64_t view_object = 0, projection_object = 0;   // (the host's handles of the camera's two framework objects)
    bool has_view = false, has_projection = false;
    float view[12] = {};                       // (world to view, 3x4 rows)
    float eye[3] = {}, at[3] = {}, up[3] = {};
    float near_ = 0, far_ = 0, fovy = 0, aspect = 0, offset[2] = {};
    uint64_t view_updates = 0, projection_updates = 0;
};

/// The environment game logic left for a frame (docs/graphics/injection.md "The environment contract"): at the entry of
/// scene_env_wm_apply 0x803da7d0 (the WorldMgr's wm env W, once a frame), the palette values the apply reads, through the
/// game's own blended getters on W+0x60 (scene_env_value_get 0x803da5b0, scene_env_color_get 0x803e2380: the
/// palettes +0x10 / +0x18 / +0x20 blended by the weight +0x28c, each index by its mix mode), and the words the wm update
/// left in W
struct MirrorEnv {
    bool have = false;
    uint64_t applies = 0;
    std::map<uint32_t, float> value;                  // (scene_env_value_get by index)
    std::map<uint32_t, std::array<float, 4>> color;   // (scene_env_color_get by index: rgba)
    bool hemi_link = false;   // (flag 0x75 HemiLightIsEnableExposureLink: the vtable +0x30 of W+0x78, else W+0x70, as apply reads it)
    float ev_adapted = 0, ev = 0, exposure_adapted = 1;   // (W+0x6b0 EV', +0x6b4 EV, +0x6bc 2^-EV': scene_env_wm_update's)
    float light[3] = {};      // (W+0xb2c..+0xb34: the main light's vector towards the light)
    float min_elevation = 0;  // (W+0x8a4: the light's least elevation, radians)
    float weight = 0;         // (W+0x2ec = P+0x28c: the palette blend's weight)
    float sky_clock = 0;      // (W+0xb5c: the sky's +0x860, the clock's blend)
    int rendering_mode = 0;   // (STOPGAP(mirror-rendering-mode): the engine scene's byte [[g_84c9e740]]+0x2e5)
    /// The volume fog's palette part: flags 0x10 / 0x11 / 0x18 / 0x19 and the two sets as env_volume_fog_set_fill
    /// 0x803da300 filled them (fog.set[i] the stack defaults when its flag is off); the values 0x12..0x16 are in value
    VolumeFogPalette fog;
    bool have_fog = false;
    std::string world_param;   // (the WorldParam the WorldMgr selected, wm_world_param_select's name; "" none yet)
    std::string probe_folder;  // (the light probes' folder the bake streaming requested (f_80fd2c00), Bake/Probe/Scene/<map>)
};

/// The palette's part of a frame's environment as hr's scene takes it (the same fields as palette_scene(const Palette&),
/// here the game's blended values by index: docs/graphics/injection.md "The environment contract"); missing lists the
/// indices the record lacks
PaletteScene mirror_palette_scene(const MirrorEnv& e);
/// The main light's travel direction (env m5, as scene_env_wm_apply stores it in [scene+0xc98]+0x6c0):
/// -normalize(W+0xb2c, max(W+0xb30, sin(W+0x8a4)), W+0xb34)
void mirror_sun_travel(const MirrorEnv& e, float out[3]);
/// The sky's palette values (SkyValues) from the record; missing lists the indices it lacks
void mirror_sky_values(const MirrorEnv& e, SkyValues& out, std::vector<std::string>& missing);
/// The volume fog's palette part (VolumeFogPalette) from the record: the flags and sets, the values 0x12..0x16 (missing:
/// the indices it lacks)
VolumeFogPalette mirror_fog_palette(const MirrorEnv& e, std::vector<std::string>& missing);

/// A terrain scene the game loaded (tera_scene_load_tscb 0x80a34fa0) and its views' last LOD scale
/// (tera_scene_view_update 0x80a3ba20) and LOD centre (the centre setter f_80b0df00, taken by the view update)
struct MirrorTerrainScene {
    uint64_t id = 0;            // (the tera scene object)
    std::string path;           // (the load's name argument as the game passed it)
    std::map<uint32_t, float> lod_scale;   // (view index -> the scale argument of its last update)
    std::map<uint32_t, std::array<float, 3>> centre;   // (view index -> the centre its last update took)
    uint64_t view_updates = 0;
    std::array<float, 3> offset{};   // (its actor's position)
    bool placed = false;
    std::string bake_variant;        // (the ending of its baked light files)
};

/// A unit's LOD parameter words Q = [[mu+0x78]+0x18] as model_lod_table_write 0x80516d50 (M, mu) finds them on entry (it
/// runs at the end of model_instance_setup and after model_probe_point_update writes Q+0x40 / +0x44), and the unit's owner
/// [mu+0x88] with the words the instance LOD choice f_836b82e0 reads of it (docs/graphics/foliage.md "Recipe: the spruce
/// trees' crowns"). STOPGAP(lod-table): the writers of Q+0x38, +0x3c, b+0x84, the kind b+0x87, Q+0x88 bit 5 and the
/// owner's words are not found; they are taken as they stand when the writer runs
struct MirrorUnitLod {
    bool have = false;
    int32_t q38 = 0, q3c = 0;
    float q34 = 0, q40 = 1, q44 = 1, q48 = -1;
    int8_t q84 = -1;
    uint8_t kind = 0;
    uint32_t q88 = 0;
    uint64_t writes = 0, coef_writes = 0;   // (the writer's runs; the coefficient stores (Mirror::unit_lod_coef))
};
struct MirrorLodOwner {
    bool have = false;
    uint64_t owner = 0, vtable = 0, units = 0;
    uint32_t e20 = 0, e30 = 0, e36 = 0;
    float d84 = 0, d88 = 0, d8c = 0, d90 = 1;
    float s1510 = 0, s1514 = 0, s1518[4] = {};   // (the screen-size rule's words, ModelLod)
    uint32_t owners_seen = 0;   // (distinct owners handed over)
};

/// A model to draw, from the calls alone (Mirror::draw_set): each placement's 3x4 rows with the scale applied
struct MirrorDrawItem {
    uint64_t id = 0;
    uint8_t walk_list = 0;   // (the walk list the group was requested into, b g+0x24a: 0 +0x3248, 1 +0x3258, 2 +0x3268)
    std::string name;
    std::string file;   // (the RomFS file of the model's resource, Model/<the bfres's name>.bfres.zs; "": not known)
    bool instanced = false;
    bool has_info = false;   // (the actor-info words were handed over: below)
    uint32_t info_flags = 0;
    float display_radius = -1, half_diagonal = 0;
    MirrorUnitLod lod;   // (the unit's LOD words at its last model_lod_table_write)
    std::vector<std::array<float, 12>> worlds;   // (its world, or each drawn instance's)
    // (an instanced model: each drawn instance's record rows (+0x30) and scale (+0x60), as handed over, for the per-instance cull)
    std::vector<std::array<float, 12>> rows;
    std::vector<std::array<float, 3>> scales;
    std::vector<uint64_t> records;   // (each drawn instance's record, the key of its bake words)
    // (an instanced model's own world, the unit's, when one was set)
    bool has_unit_world = false;
    std::array<float, 12> unit_world{};
};

/// The models' lighting inputs as game logic writes them: the shape user params (shape_user_param_write 0x800a8ae0:
/// unit, index, 4 words; index 6 the probe-light slot, the bake index [[g_84ca75f0]+0x120] the bake words), the probe
/// points by slot (probe_points_set 0x82d03360), a pre-actor instance record's bake words (f_83b0dcd0: the index and
/// the two words), and the streaming positions (bake_scene_stream_update: 0 the bake grid's at 0x8083fc9c, 1 the probe
/// streaming's at 0x80840638; the player position, MapQuery vfunc +0x30)
struct MirrorLighting {
    std::map<uint64_t, std::map<uint32_t, std::array<uint32_t, 4>>> shape_params;
    std::map<uint32_t, std::array<float, 3>> probe_points;
    std::map<uint64_t, uint32_t> instance_probe;   // (a pre-actor instance's slot)
    uint64_t instance_probe_calls = 0;
    struct Bake {
        uint32_t index = 0, w0 = 0, w1 = 0;
    };
    std::map<uint64_t, Bake> instance_bake;
    /// The key of the bake entry whose words the game last set, by unit and by pre-actor instance record (guid, check)
    std::map<uint64_t, std::pair<uint64_t, uint32_t>> unit_bake_key, instance_bake_key;
    uint64_t bake_key_calls[3] = {}, bake_key_erased = 0;
    /// The game's bake options: the row, the sampler's name, whether it is on
    std::map<uint32_t, std::pair<std::string, uint32_t>> bake_options;
    bool have_position[2] = {};
    float position[2][3] = {};
    uint64_t shape_param_calls = 0, probe_point_calls = 0, instance_bake_calls = 0;
    /// The per-material parameters game logic sets on a unit (the ModelUnit vfuncs +0x108..+0x178: (unit, material, the
    /// parameter's index in the material's shader parameters, the value's bytes)); by unit, then (material, parameter)
    std::map<uint64_t, std::map<std::pair<uint32_t, uint32_t>, std::vector<uint8_t>>> material_params;
    /// Per unit at the fence: which materials and bones show, and by (material, sampler) the textures its animations put there
    struct Animated {
        uint32_t material_bits[4], bone_bits[8];
        std::map<std::pair<uint32_t, uint32_t>, std::string> textures;
    };
    std::map<uint64_t, Animated> animated;
    uint64_t material_param_calls = 0;
    /// c4 +0x34, the seed (libs nn::g3d): by unit, the s0 of its last shape_unit_seed_write 0x800a87a0; by
    /// pre-actor instance record, the value shape_block_lod_seed_write stored (0x800a9864)
    std::map<uint64_t, float> unit_seed, instance_seed;
    /// The scene's clocks at the fence (S = [[g_84ca9cc0]+0x38]): S+0x3b14, +0x3b18 (words), +0x3b3c, +0x3b40 (floats),
    /// then the four (period, time) at +0x3bd8 (hr::port::view::SceneClocks)
    bool have_clocks = false;
    uint32_t clock_w3b14 = 0, clock_w3b18 = 0;
    float clock_f3b3c = 0, clock_f3b40 = 0, clocks[8] = {};
    /// The procedural struct's player and wind inputs (scene_env_procedural_update 0x80498354): G+0x29c..+0x2ac (5),
    /// [scene+0xb68]+0x2860.. (8), scene+0xdf8, +0xdec..+0xdf4, +0xeb4, +0xeb8 (hr::PlayerWind)
    bool have_player_wind = false;
    float player_wind[19] = {};
    /// Engine-computed blocks (pure functions, taken until ported): by bank (3 the main view's gsys_context copy, 6 the
    /// main view's environment item, 0x8d0 bytes: item + k is c6 +0x1f0 + k), by the present they were computed in; the last 8
    std::map<uint32_t, std::map<long long, std::vector<uint8_t>>> engine_blocks;
    /// Each model's cull flags at its last cull_cpu_shapes call (h[model+0x10] & w1)
    std::map<uint64_t, uint32_t> cull_flags;
    /// Per model, its sphere [model+0x60] (x, y, z, r, model space) at its last cull_cpu_shapes call (engine-computed)
    std::map<uint64_t, std::array<float, 4>> model_spheres;
    /// Each model's h[model+0x2fc] and its shape items' path flags w[SI+0x54] by shape entry index h[SI+0x18], at its
    /// last cull_cpu_shapes call (engine-computed: model_unit_init 0x8051ce68 / 0x8051ce74 / 0x8051d3ec)
    /// instanced_items: the shape indices whose item is instanced ([SI] == 0x84c324d0, the instanced drawer's vtable);
    /// has_instance_set: [model+0x48] is set
    struct ShapeFlags {
        uint16_t unit_2fc = 0;
        bool has_instance_set = false;
        std::map<uint32_t, uint32_t> path_flags;
        std::set<uint32_t> instanced_items;
    };
    std::map<uint64_t, ShapeFlags> shape_flags;
};

/// The foliage's inputs (docs/graphics/injection.md "The foliage at the seam"): the scene's three names and the
/// manager's kind bits (foliage_scene_setup 0x80c61e40), and per frame the wind, the step rate and the flags
/// (cull_frame_begin 0x805879e0's reads)
struct MirrorFoliage {
    bool have_scene = false;
    std::string names[3];   // (args +0x20, +0x130, +0x240)
    uint32_t kind_bits = 0;   // (F+0x30 before the setup)
    uint64_t frames = 0;
    float wind[8] = {};   // ([[g_84c9e898]+0x578]+0x12bc)
    float step = 0;       // ([0x84eb4b20+0x10])
    uint8_t flags[0x32] = {};   // (F+0x140)
};

/// A model of a shown group that draw_set leaves out, and the first of the engine's draw tests ("What makes a model
/// draw" in docs/graphics/injection.md) the calls say it fails: "G2" the group is released or made hidden (g+0x241
/// bit 0, g+0x240 bit 3), "N3" its views word is 0, "M3" no handed-over instance is drawn, "-" no world call and no
/// instance set yet
struct MirrorHeld {
    uint64_t id = 0;
    std::string name;
    const char* test = "-";
};

class Mirror {
public:
    /// Called (under no lock of the mirror's) when a model's resource file is first known, on the thread that
    /// initialised it (the name given is the file, Model/...bfres.zs): the host looks up or loads the model's resources then
    void on_model_named(std::function<void(uint64_t model, const std::string& name)> f) {
        std::lock_guard<std::mutex> l(lock_);
        on_named_ = std::move(f);
    }
    /// The models of the groups now shown, as the calls placed them: a model with a world call (kWorld) at it, an
    /// instanced model at its drawn instances (flag bit 0) of the last set handed over; a model with neither is left
    /// out. The main view's camera with it. From any thread
    std::vector<MirrorDrawItem> draw_set(std::vector<MirrorHeld>* held = nullptr) const;

    // ---- visibility (any thread), as the setters write it: the views word w[mu+8] (0xffffffff at construction; the
    // model component writes -(shown)), an instance record's drawn bit (h+0x86 bit 0), and the group's flag byte g+0x240
    // at creation and its release (g+0x241 bit 0)
    void model_views(uint64_t model, uint32_t views);
    void instance_shown(uint64_t record, bool shown);
    void group_flags(uint64_t group, uint8_t flags);
    void group_released(uint64_t group);
    /// actor_model_state_update 0x800d43d0 writing bit 0 of w[mu+8] (the main view) from the actor's draw state D+0xe5
    void model_view_bit0(uint64_t model, bool on);

    // ---- the draw request (any thread): game logic appending a group to its scene's walk list k = b g+0x24a
    // (model_group_walk_list_add 0x803f2d60 and its inlined copies, at the store: the list had room). walk_frame closes
    // the frame's window at the host's fence: draw_set draws the groups requested in the window it closed
    void walk_add(uint64_t group, uint8_t list);
    void walk_frame();
    /// The cross-check: a group in the engine's walk list k at the fence (check_walk_end tallies the mirror's extras)
    void check_walk(uint64_t group, uint8_t list);
    void check_walk_end();

    // ---- poses (any thread): a model's skeleton object (SK = [mu+0xf8]), and a bone record a pose writer wrote (its flag
    // word, the local 3x4 rows and scale), keyed by SK
    void model_skeleton(uint64_t model, uint64_t skeleton);
    void pose_record(uint64_t skeleton, uint32_t bone, uint32_t flags, const float rows[12], const float scale[3]);
    /// A model's bones and world as the calls left them (false: no state)
    bool call_state(uint64_t model, MirrorCallState& out) const;
    /// The engine's bone world matrices at the fence (the cross-check of hr's skeleton pass), kept until the next check_begin
    void check_bone_world(uint64_t model, uint32_t bone, const float rows[12]);
    std::map<uint64_t, std::map<uint32_t, std::array<float, 12>>> checked_bone_worlds() const;
    /// The engine's bone records at the fence (flags, 3x4 rows, scale: 16 floats, the flags' bits as the first), from check_bone
    std::map<uint64_t, std::map<uint32_t, std::array<float, 16>>> checked_bone_records() const;

    // ---- resources (any thread): a bfres model of a loaded file (res_model: the host's handle of it), and the bfres model a
    // model is made from; the unit's actor-info words as the game set them (flags, DisplayRadius, half diagonal)
    void resource_model(uint64_t res_model, const std::string& file_name, const std::string& model_name);
    void model_resource(uint64_t model, uint64_t res_model);
    void unit_info(uint64_t model, uint32_t flags, float display_radius, float half_diagonal);
    /// model_lod_table_write's entry: the unit's Q words (MirrorUnitLod) and its owner's words (MirrorLodOwner, owner 0: none)
    void unit_lod(uint64_t model, const MirrorUnitLod& q, const MirrorLodOwner& owner);
    MirrorLodOwner lod_owner() const;
    /// The unit's Q+0x40 / +0x44 as shape_block_lod_seed_write stores them (the placement's coefficients)
    void unit_lod_coef(uint64_t model, float q40, float q44);

    // ---- calls (any thread; game logic calls the setters concurrently from its executors)
    void model_call(uint64_t model, const MirrorCall& c);
    /// An instanced model's instances: each handed over (instance), then the set complete (instances_commit). The
    /// set replaces the last one; between handovers it stays as it was
    void instance(uint64_t model, uint64_t record, const float rows[12], const float scale[3], uint16_t flags);
    void instances_commit(uint64_t model);
    /// The camera (camera: the host's handle of the game's camera; view_object its view's framework object)
    void camera_view(uint64_t camera, uint64_t view_object, const float rows[12], const float eye[3], const float at[3], const float up[3]);
    void camera_projection(uint64_t camera, uint64_t projection_object, float near_, float far_, float fovy, float aspect,
                           const float offset[2]);
    /// The main view's camera: the camera whose view object game logic bound to the main layer (layer index 0 of the
    /// layer table, camera_bind); before any bind, the one whose view object the engine's main view took last
    /// (check_camera). false: none yet
    bool main_camera(MirrorCamera& out) const;
    /// camera_layer_bind 0x83b166e0 binding a camera to a layer (layer: the layer object L, index its index in
    /// [[g_84ea1cf0]+0x28]; view_object V = L+0x78, projection_object P = L+0x80; slot the camera slot)
    void camera_bind(uint64_t layer, uint32_t index, uint64_t view_object, uint64_t projection_object, uint32_t slot);

    // ---- the environment set (env_set_apply 0x80c7b590 at its store of D+0x588): a model scene's active set (scene S,
    // main: S is the Main scene, entry 0 of [[g_84eb50a8]+0x58]), its name (R+8), its index and data set
    void env_set(uint64_t scene, bool main, const std::string& name, uint32_t set, uint32_t data_set);
    /// The Main scene's active env set's name ("" none yet)
    std::string main_env_set() const;

    // ---- the environment (MirrorEnv): the palette values by index, the flags and the wm words, once a frame
    void env_palette(const uint32_t* value_index, const float* values, uint32_t n_values, const uint32_t* color_index,
                     const float* colors, uint32_t n_colors, uint32_t flags, const float* words, uint32_t n_words);
    /// The models' lighting inputs (MirrorLighting)
    void shape_param(uint64_t unit, uint32_t index, const uint32_t words[4]);
    void instance_probe(uint64_t instance, uint32_t slot);
    void probe_point(uint32_t slot, const float point[3]);
    void instance_bake(uint64_t record, uint32_t index, uint32_t w0, uint32_t w1);
    void bake_option(uint32_t row, const char* name, uint32_t enabled);
    void bake_key(uint64_t owner, int kind, uint64_t guid, uint32_t check);
    void stream_position(uint32_t which, const float p[3]);
    MirrorLighting lighting() const;
    /// The engine blocks held now (MirrorLighting::engine_blocks): blocks sent after a frame's hand-over (c3 is sent at the
    /// next B693) taken by the frame's draw
    std::map<uint32_t, std::map<long long, std::vector<uint8_t>>> engine_blocks() const;
    void material_param(uint64_t unit, uint32_t material, uint32_t param, const uint8_t* bytes, uint32_t size);
    void animated(uint64_t unit, MirrorLighting::Animated&& look);
    void unit_seed(uint64_t unit, float seed);
    void instance_seed(uint64_t record, float seed);
    void scene_clocks(const uint8_t bytes[48]);
    void player_wind(const float words[19]);
    void engine_block(uint32_t bank, long long present, const uint8_t* bytes, uint32_t size);
    /// A present's EB_GUEST_DELTA (model_mirror.c fs_flush): applied to the registration objects' copy
    void guest_delta(long long present, const uint8_t* bytes, uint32_t size);
    /// The registration objects as of the last present sent (GuestObjects::present), and the last presents' deltas (oldest
    /// first) when stats is given
    GuestObjects frame_objects(std::vector<GuestDeltaStats>* stats = nullptr) const;
    void model_cull_flags(uint64_t model, uint32_t flags);
    void model_sphere(uint64_t model, const float sphere[4]);
    void model_shape_flags(uint64_t model, uint32_t unit_2fc, uint32_t count, const uint32_t* pairs);
    void foliage_scene(const std::string names[3], uint32_t kind_bits);
    void foliage_frame(const float wind[8], float step, const uint8_t flags[0x32]);
    MirrorFoliage foliage() const;
    /// The WorldMgr's WorldParam name (wm_world_param_select)
    /// The environment hr computed (hr/world_env_port.h) in place of the handed-over one (its values, colours, fog and words)
    void env_computed(const MirrorEnv& e);
    void world_param(const std::string& name);
    /// The light probes' folder the bake streaming requested (f_80fd2c00)
    void probe_folder(const std::string& path);
    /// The last frame's environment (have false: none yet)
    MirrorEnv env() const;

    // ---- the terrain module's handover: a tera scene loaded from its tscb (the load's name), and its views' per-frame
    // update with the LOD scale
    void terrain_scene(uint64_t scene, const std::string& path);
    void terrain_view(uint64_t scene, uint32_t view, float lod_scale);
    /// The centre setter f_80b0df00 storing a view entry's pending centre (entry: the scene's 0xf8-byte view entry)
    void terrain_centre_set(uint64_t scene, uint64_t entry, const float centre[3]);
    /// tera_scene_view_update taking the entry's pending centre (0x80a3bb38..0x80a3bb58), inside the view update of this thread
    void terrain_centre_take(uint64_t scene, uint64_t entry);
    /// The scene's unload (f_80a2ee50, from the module's unload f_80a2ea40)
    void terrain_scene_placed(uint64_t scene, const float offset[3], const char* bake_variant);
    void terrain_scene_unload(uint64_t scene);
    std::vector<MirrorTerrainScene> terrain_scenes() const;

    // ---- the cross-check at the frame fence: the engine's fields against the calls' state (mirror-from-calls must
    // equal them). Each returns nothing; the counts and the first differences go to the dump.
    void check_begin();
    void check_bone(uint64_t model, uint32_t bone, const float rows[12], const float scale[3], uint32_t flags);
    void check_visibility(uint64_t model, const uint32_t* bone_bits, uint32_t nbone_words, const uint32_t* shape_bits,
                          uint32_t nshape_words);
    /// The engine's main view taking a camera: its view object's matrix and its projection object's parameters
    /// (near, far, fovy, aspect, offset x, y), which must equal the last handover. Any time, any thread
    void check_camera(uint64_t view_object, const float rows[12], uint64_t projection_object, const float params[6]);

    // ---- lifetime (any thread)
    void model_created(uint64_t model);                        // (a model was initialised from a resource)
    void model_destroyed(uint64_t model);
    void model_grouped(uint64_t group, uint64_t model, bool owned, const char* name, uint64_t impl);
    void group_shown(uint64_t group, uint64_t scene);          // (scene 0: hidden)
    void group_destroyed(uint64_t group);
    void group_cleared(uint64_t group);                        // (the group's node list emptied in place; the group lives on)
    /// The fence walk's groups (last_) against the lifetime hooks' membership (groups_, a model counted where its
    /// .group is the group): "" when equal, else the counts and up to 12 names each way
    std::string membership_diff() const;
    /// The groups now shown (in a scene), for the host's snapshot
    std::vector<uint64_t> shown_groups() const;

    // ---- the frame's state (one thread, between begin and end)
    void frame_begin(int64_t frame);
    void group_state(MirrorGroupState&& g);
    void frame_end();

    /// The last complete frame's models, one line each, then a summary, to `line`
    void dump(void (*line)(const char*)) const;

    struct Counts {
        uint64_t created = 0, destroyed = 0, grouped = 0, shown = 0, hidden = 0, groups_destroyed = 0, groups_cleared = 0;
        uint64_t live_models = 0, live_groups = 0, shown_groups = 0;
    };
    Counts counts() const;

private:
    struct Model {
        uint64_t group = 0;
        std::string name;
        std::string file, res_name;   // (from its resource)
        bool has_info = false;
        uint32_t info_flags = 0;
        float display_radius = -1, half_diagonal = 0;
        MirrorUnitLod lod;
        uint32_t views = 0xffffffffu;
        uint64_t impl = 0;
        bool owned = false;
    };
    std::map<uint64_t, uint8_t> walk_adding_, walk_requested_;   // (group -> list k: the open window, the last closed one)
    struct Group {
        uint64_t scene = 0;
        uint8_t flags = 1;        // (g+0x240 as created)
        bool released = false;    // (g+0x241 bit 0)
        std::vector<uint64_t> models;   // (in the order they were grouped)
    };
    // (the calls' state, sharded by model so concurrent executors seldom share a lock)
    static constexpr unsigned kShards = 64;
    struct Shard {
        mutable std::mutex lock;
        std::map<uint64_t, MirrorCallState> models;
    };
    Shard shards_[kShards];
    Shard& shard(uint64_t model) { return shards_[(model >> 4 ^ model >> 12) % kShards]; }
    const Shard& shard(uint64_t model) const { return shards_[(model >> 4 ^ model >> 12) % kShards]; }
    void drop_calls(uint64_t model);

    // (the cross-check's tallies, under lock_)
    struct Check {
        uint64_t bones_same = 0, bones_differ = 0, bones_no_call = 0, bones_reset = 0, bones_posed = 0;
        uint64_t world_same = 0, world_differ = 0, world_no_call = 0, world_no_call_pending = 0, world_only_before_group = 0;
        uint64_t inst_models_same = 0, inst_models_differ = 0, inst_models_no_handover = 0, inst_live = 0, inst_live_found = 0;
        uint64_t vis_same = 0, vis_differ = 0;
        uint64_t walk_same = 0, walk_list_differ = 0, walk_engine_only = 0, walk_mirror_only = 0;
        std::set<uint64_t> walk_seen;
        std::vector<std::string> walk_first;
        std::vector<std::string> first;   // (the first differences, for the log)
    } check_;
    void check_note(std::string s);

    std::function<void(uint64_t, const std::string&)> on_named_;
    std::map<uint64_t, std::pair<std::string, std::string>> res_models_;
    std::map<uint64_t, uint64_t> skeletons_;   // (SK -> model)
    std::map<uint64_t, std::map<uint32_t, std::array<float, 12>>> bone_worlds_;
    std::map<uint64_t, std::map<uint32_t, std::array<float, 16>>> bone_records_;   // (the fence's engine bone worlds)   // (res_model -> file, model name)
    mutable std::mutex lock_;
    std::map<uint64_t, MirrorCamera> cameras_;
    std::map<uint64_t, MirrorTerrainScene> terrain_;
    std::map<uint64_t, std::array<float, 3>> terrain_pending_;   // (view entry -> the centre set and not yet taken)
    uint64_t main_view_object_ = 0;
    struct Layer {
        uint64_t layer = 0, view_object = 0, projection_object = 0;
        uint32_t slot = 0, binds = 0;
    };
    std::map<uint32_t, Layer> layers_;   // (by layer index)
    struct CameraBindCheck {
        uint64_t same = 0, differ = 0;
    } bind_check_;
    std::string main_env_set_;
    uint64_t env_set_applies_ = 0;
    MirrorEnv env_;
    mutable std::mutex lighting_lock_;
    MirrorLighting lighting_;
    mutable std::mutex frame_objects_lock_;
    GuestObjects frame_objects_;
    std::vector<GuestDeltaStats> frame_stats_;   // (the last 32 presents')
    MirrorFoliage foliage_;
    MirrorLodOwner lod_owner_;
    std::set<uint64_t> lod_owners_;
    struct CameraCheck {   // (cumulative: the engine takes the camera every frame)
        uint64_t same = 0, differ = 0, unknown = 0;
        std::string first;
    } camera_check_;
    std::map<uint64_t, Model> models_;
    std::map<uint64_t, Group> groups_;
    Counts counts_;
    int64_t frame_ = -1, last_frame_ = -1;
    std::vector<MirrorGroupState> building_, last_;
};

}  // namespace hr
