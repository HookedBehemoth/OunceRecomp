// A zoo scene (--scene NAME): the actors an in-game zoo description places (games/oot/zoo/NAME.toml, the format
// tools/dump/make_zoo.py reads), and the base map's actors it keeps (from the map's Static and Dynamic bancs in the
// romfs), each as a model file and a world matrix. For rendering the same scene the game drew in a capture of that
// overlay. A sample (games/oot/zoo/samples/NAME.toml, tools/dump/sample_from_run.py) adds the game's view: [capture]
// (the run and its frame), [camera] (the main view's matrices) and [environment] (the captured sun and exposure, for
// checks only: the zoo computes both from the files).
#pragma once

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "render/scene_inputs.h"

namespace hr {
class Romfs;
}

namespace zoo {

struct Placed {
    std::string actor;   // (the Gyaml name)
    std::string model;   // (romfs path: Model/<file>.bfres.zs; empty: none found)
    uint64_t hash = 0;   // (the banc's Hash: the bake files' ModelElements Guid "<hash>_0"; 0: none (the description's actors))
    // (the banc's Bakeable: such actors stay out of the sun cascades when the map has the static depth shadow
    // (I by the Kokiri capture's cascades; no reader of Bakeable on the way to the cascade lists was found))
    bool bakeable = false;
    // (its GameActorInfo row has IsFarActor or IsForceEnableStaticDepthShadow: no dynamic depth shadow while the static depth
    // shadow is on (f_805134c0 0x80514960, C by the code))
    bool static_shadow_actor = false;
    // (its GameActorInfo row, as model_unit_actor_info_flags puts it in the unit's +0x88: IsBakeCaster 0x80000, IsFarActor
    // 0x100000, IsForceEnableStaticDepthShadow 0x2000; an actor without a row: none of them (only bits 0 and 0x800))
    uint32_t unit_flags = 0;
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // (3x4 rows: translate x Ry... (see scene.cpp))
    // (drawn by the pre-actor renderer (pre-actor.md): its slot's bit 13 (eligible) and bit 12 (displayed) set; the model is
    // then the ActorInfo row's Model/<ModelProjectName>.<FmdbName>, one instance set per type)
    bool preactor = false;
};

/// A sample's [capture], [camera] and [environment] tables
struct SampleDesc {
    std::string run, frame;          // (work/oot/runs/<run>; its frame file)
    uint32_t render_size[2] = {0, 0};
    std::string banc_files;          // (the capture's GameBancParam Banc.Main "<folder>/<file>": a cross-check)
    // (a seeded capture (games/oot/patches/determinism.c, debug.seed): the seed, the dumped present, and the timed inputs
    // file's eset creations (eset name -> the presents it was created at, in log order). Capture-timed inputs
    // (docs/graphics/zoo-inputs.md): the run's creation times, which streaming moves from run to run)
    bool have_seed = false;
    uint32_t seed = 0;
    int present = 0;
    std::map<std::string, std::vector<int>> eset_created;
    std::map<std::string, std::vector<int>> emitter_created;   // (eset name -> its RandomType 0 emitters' creations)
    // ([vfx]: c14 +0x1c0, the Vfx3 system's wind [sys+0xea0]. STOPGAP(vfx-wind): the capture's; the wind state is not modelled)
    bool have_vfx_wind = false;
    float vfx_wind[3] = {};
    bool have_camera = false;
    float eye[3] = {}, forward[3] = {}, up[3] = {};
    float fovy_deg = 0, near = 0, far = 0, aspect = 0;
    float view[12] = {}, inv_view[12] = {}, proj[16] = {}, view_proj[16] = {};   // (row-major, m0 as the game wrote it)
    hr::PlayerWind player_wind;      // ([player_wind]: env 0x23c..0x2ac; its position is look_at, env 0x230)
    bool have_look_at = false;
    float look_at[3] = {};           // (env 0x230: the camera's look-at point, above the player)
    // (the sun shadow's focus, the quality entry +0: the depth grid's measured depth as view_focus_smooth eased it
    // over frames (shadows.md "Recipe: the focus distance"): history state, a captured state input like EV'; NaN: none)
    float shadow_focus = std::numeric_limits<float>::quiet_NaN();
    bool have_clocks = false;        // ([camera] clocks: c3 m3, the four clock phases, history state)
    float clocks[4] = {};
    bool have_sun = false;
    float sun_travel[3] = {};        // (env m5 captured)
    // (the world clock in seconds, the clock object [env+0xd48] word +0x28 (palette-chain.md "Recipe: the time-of-day
    // sun"): a captured state input, the time-of-day sun's input; -1: none)
    int64_t clock = -1;
    // ([world_offset]: per banc instance (h<Hash>) or actor, how the capture's draws split the world translation:
    // "cell", "full" or "zero" (sample_from_run.py world_offset_modes). STOPGAP(world-offset-full): the full path's selecting byte
    // [[model+0x48]+0x70] bit 0 has no traced writer)
    std::map<std::string, std::string> world_offset;
    // ([shape_seed]: per banc instance (h<Hash>) or actor, the capture's c4 +0x34, the per-model random. STOPGAP(shape-seed):
    // f_800a9540 writes (float)u / 2^32 with u the word at [item_model+0x18]+8, whose item root is not traced)
    std::map<std::string, float> shape_seed;
    // ([placement]: the pre-actor display judge's reference points P_k (pre-actor.md "The reference points"), as the last
    // 'trav' update judged with: history state, a captured state input; bit k of judge_have: point k set)
    uint32_t judge_have = 0;
    float judge_point[7][3] = {};
    float exposure_value = -1;       // (-log2 env 0x380 captured)
    // (env 0x38c: EV' as the game's adaptation left it at the present: history state, a captured state input like the
    // fluid's update count (docs/graphics/zoo-inputs.md); NaN: none)
    float exposure_value_adapted = std::numeric_limits<float>::quiet_NaN();
    // ([volume_fog]: the fog's run-time state, the words volume_fog_update 0x80491580 writes from what earlier frames
    // summed: the SceneContext's +0x188 clock, +0x1c4 frame, +0x1f0 wind, +0x18c / +0x1ac z power (this
    // frame's, the previous), +0x1ec the height map's layer (the player's height picks it). STOPGAP(fog-state): the sample's
    // captured values; the zoo does not run the frames that sum them)
    bool have_fog_state = false;
    float fog_clock = 0, fog_wind[3] = {}, fog_zpow = 1, fog_zpow_last = 1;
    uint32_t fog_frame = 0;
    int fog_height_map_layer = 0;
};

/// A terrain scene the map draws: TerrainArc/<scene>.tscb (romfs) or the same file in an
/// actor pack (pack: Pack/Actor/<actor>.pack.zs member TerrainArc/<scene>.tscb), its tiles in romfs TerrainArc/<scene>/,
/// placed at offset (the placing actor's Translate; the map's own terrain at the origin)
struct TerrainRef {
    std::string scene, pack, from;   // (from: "GameBancParam" or the actor's banc)
    float offset[3] = {0, 0, 0};
};

struct SceneDesc {
    std::string name, base, start;
    std::string path;                // (the description's file)
    int hour = -1, minute = 0;       // (the clock the map loaded at; -1: none given)
    std::vector<std::string> keep;
    std::vector<std::string> flags;  // (game flags set (`flags = [...]`); the rest are false, a new save's; actors' Presence)
    uint32_t absent = 0;             // (actors left out by their Presence flag)
    std::vector<Placed> placed;
    std::vector<Placed> effects;     // (the bancs' EftLoc_* actors: no model; the effect file Effect/<actor> (vfx.h))
    // (the bancs' VolumeFogArea actors (volume_fog_area records at SceneContext +0x5e0), present by their Presence flag whatever `keep` says: Dynamic.FogParams
    // (the blackboard's default "Default" when absent), Translate, Rotate (radians), Scale)
    struct FogArea {
        std::string params;
        float t[3] = {}, r[3] = {}, s[3] = {1, 1, 1};
    };
    std::vector<FogArea> fog_areas;
    std::vector<std::string> notes;
    bool sample = false;             // (a games/oot/zoo/samples/*.toml)
    SampleDesc s;
    std::string banc_main;           // (Banc/<folder>/<file>: from the map's GameBancParam (Banc.Main), else <base>/<base>)
    // (GameBancParam SceneShadowSetting.IsEnableStaticDepthShadow, $parent followed: the gate of env 0x3e0..0x3ec, the
    // fade from the sun's mask to the bake (scene_env_procedural_update f_80494700: env 0x3e0..0x3ec))
    bool static_depth_shadow = false;
    // (the static depth shadow's box (C): SceneShadowSetting.ManualStaticDepthShadowAABBMin / Max, each the
    // first of the $parent chain that sets it; IsEnableAutoCalcSDShadowAABB: the game fits the box itself (how is not read))
    bool static_aabb_auto = false;
    int static_aabb_have = 0;   // (bit 0 Min, bit 1 Max)
    float static_aabb[2][3] = {};
    // (the terrain: GameBancParam TerrainSceneName ($parent followed), and every banc actor whose name is a TerrainArc
    // folder with a scene file (the Deku Tree's floors InsideTheDekuTree_01..05, Kakariko's KakarikoVillage_02); and
    // TerrainSceneCategoryForBake (the bake files' adult / child pick: STOPGAP(terrain-bake-category)))
    std::vector<TerrainRef> terrain;
    uint32_t terrain_bake_category = 0;
    // (GameBancParam RenderingMode, $parent followed: the enum's index by its table g_83f38bb0 (the parse f_80f5d470;
    // the field at param +0x2e4, getter f_8083f6a0), -1 when no file of the chain sets it. Taken as the graphics mode byte
    // [g_84e5e258]+0x2e5 (I: that byte comes from the env object's vfunc +0x180, f_803ed930 0x803edac4, whose read of
    // this field is not found; the four captures agree: Kokiri / Sage / Hyrule Field 0, the Deku Tree 1). The env cube's
    // cull far reads it (f_80ea2d60: 45 when 0, else 100)
    int rendering_mode = -1;
    // (the projection shadow B (gsys_projection1; ubo_shadow_cascade_write f_80425950 -> ubo_projection_tex_write
    // 0x80426710; C by the Kokiri capture): GameBancParam EnvSetName ->
    // gsys/EnvSetParam/<name> ProjShadowB (the texture) and Shadow (ModelSceneShadowParam ProjectionShadow[1]: the projector's
    // name, density, bias) -> EnvObj's agl EnvObjMgrParam lists -> the agl ProjectorParam of that name (the projector's view)
    struct ProjShadow {
        bool on = false;
        std::string env_set, texture, projector;
        float pos[3] = {}, at[3] = {}, up[3] = {0, 1, 0};
        float fovy_deg = 0, aspect = 1, near = 1, far = 10000;
        int type = 0;            // (ProjectorParam ProjType: 0 perspective (C); others not read)
        bool repeat = false;
        float density = 1, bias_rotate = 0, bias_scale[2] = {1, 1}, bias_trans[2] = {0, 0};
        std::string why;         // (off: why)
    } proj_shadow_b;
    // (SSAO, pass_ssao_chain 0x802a0590's parameters: GameBancParam EnvSetName -> gsys/EnvSetParam/<name> Shadow -> ModelSceneShadowParam SSAO (the
    // $parent chain followed); why: off, or the file missing)
    hr::SceneInputs::Ssao ssao;
    std::string ssao_why;
    uint32_t from_static = 0, from_dynamic = 0, without_model = 0;   // (placed actors by banc; kept actors with no model)
    uint32_t by_model_info = 0, by_file_name = 0;                    // (how the models were found)
    // (the pre-actor placements (UsePreActorRenderer with a model): displayed, left out by the gather (point 0 beyond
    // LoadRadius + UnloadRadiusOffset), left out by the display test (DisplayRadius); placed: false when no judge point)
    uint32_t preactor_shown = 0, preactor_not_gathered = 0, preactor_hidden = 0;
    bool preactor_rule = false;
};

/// games/oot/zoo/<name>.toml, else games/oot/zoo/samples/<name>.toml; empty: neither exists
std::string scene_path(const std::string& name);

/// Reads the description (path) and the base map's bancs (romfs Banc/<banc_main>_Static and _Dynamic .bcett.byml.zs).
/// An actor's model: its actor pack's ModelInfo (Pack/Actor/<actor>.pack.zs: the ActorParam's ModelInfoRef ->
/// Model/<ModelProjectName>.<FmdbName>.bfres.zs), else a model file named after the actor (Model/<anything>.<actor>.bfres.zs)
bool load_scene(const hr::Romfs& romfs, const std::string& path, SceneDesc& out, std::string& error);

}  // namespace zoo
