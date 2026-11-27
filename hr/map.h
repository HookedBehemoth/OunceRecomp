// A map's contents from the romfs: the base map's kept actors (its Static and Dynamic bancs, Banc/<banc_main>_Static and
// _Dynamic .bcett.byml.zs), each as a model file and a world matrix, with what the map's GameBancParam chain sets for
// the frame (the static depth shadow, the terrain scenes, RenderingMode, the projection shadow B, SSAO), the effect
// locators and the fog areas. The host says which actors it keeps, which game flags are set and where the pre-actor
// judge's reference points are (MapQuery); the zoo fills those from a scene description or a sample (zoo/scene.h).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "scene_inputs.h"

namespace hr {

class Romfs;

struct Placed {
    std::string actor;   // (the Gyaml name)
    std::string model;   // (romfs path: Model/<file>.bfres.zs; empty: none found)
    uint64_t hash = 0;   // (the banc's Hash: the bake files' ModelElements Guid "<hash>_0"; 0: none (the host's extra actors))
    // (the banc's Bakeable: such actors stay out of the sun cascades when the map has the static depth shadow
    // (I by the Kokiri capture's cascades; no reader of Bakeable on the way to the cascade lists was found))
    bool bakeable = false;
    // (its GameActorInfo row has IsFarActor or IsForceEnableStaticDepthShadow: no dynamic depth shadow while the static depth
    // shadow is on (f_805134c0 0x80514960, C by the code))
    bool static_shadow_actor = false;
    // (its GameActorInfo row, as model_unit_actor_info_flags puts it in the unit's +0x88: IsBakeCaster 0x80000, IsFarActor
    // 0x100000, IsForceEnableStaticDepthShadow 0x2000; an actor without a row: none of them (only bits 0 and 0x800))
    uint32_t unit_flags = 0;
    // (the unit's LOD inputs from its ActorInfo row (model_unit_actor_info_flags 0x80511c04..0x80511c5c): Q+0x20 the row's
    // DisplayRadius, -1 when the actor has no ActorInfo row; Q+0x24 half the diagonal of ModelAabbMax - ModelAabbMin, written
    // only when its square is > 0 (lod_half_diag_set))
    float lod_display = -1, lod_half_diag = 0;
    bool lod_half_diag_set = false;
    // (the placement's Dynamic GameModelController_LodStartDistCoef / _LodMaxLevelDistScale, float members only, else 1.0,
    // as f_800a9540 0x800a97a0..0x800a97e8 reads them (0x800aaab8.., the 0xd2 type test 0x800aaf64) for Q+0x40 / +0x44)
    float lod_start_coef = 1, lod_max_level_scale = 1;
    float world[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};   // (3x4 rows: translate x Ry... (srt_matrix))
    float scale[3] = {1, 1, 1};   // (the banc's Scale, which world holds too)
    // (world without the scale (srt_matrix with scale 1): the rows a pre-actor instance record holds at +0x30, which
    // model_world_matrix_set_full scales by column for its world sphere (instance_world_sphere))
    float rows[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    // (drawn by the pre-actor renderer (pre-actor.md): its slot's bit 13 (eligible) and bit 12 (displayed) set; the model is
    // then the ActorInfo row's Model/<ModelProjectName>.<FmdbName>, one instance set per type)
    bool preactor = false;
    // (its row's IsSinglePreActorRender (info+0xbc bit 16): the type's model has no instance set and its matrix buffer
    // carries the placement. STOPGAP(preactor-single-instanced): that the bit decides this is a data match (the walk's
    // 215 named models in verify_hf_batch15: the 128 with the bit have placed matrices and no instance set, the 87 without
    // it have instance sets and the template's matrices); the code path is U (pre-actor.md))
    bool preactor_single = false;
    // (c4 +0x34, the per-model random: (float)u x 2^-32 with u = slot+8 = murmur3_32 of the banc Hash's decimal string
    // (f_805cf0e0 at banc load; shape_block_lod_seed_write 0x800a9540 writes it, blocks-camera.md); 0: no Hash)
    float shape_seed = 0;
};

/// A terrain scene the map draws: TerrainArc/<scene>.tscb (romfs) or the same file in an
/// actor pack (pack: Pack/Actor/<actor>.pack.zs member TerrainArc/<scene>.tscb), its tiles in romfs TerrainArc/<scene>/,
/// placed at offset (the placing actor's Translate; the map's own terrain at the origin)
struct TerrainRef {
    std::string scene, pack, from;   // (from: "GameBancParam" or the actor's banc)
    float offset[3] = {0, 0, 0};
};

/// What the host decides for load_map
struct MapQuery {
    std::string base;                // (the map: Banc/GameBancParam/<base>; empty: no map, only `extra`)
    std::vector<std::string> keep;   // (the banc actors placed, by Gyaml name; "*": all)
    std::vector<std::string> flags;  // (game flags set; the rest are false, a new save's; actors' Presence)
    // (the pre-actor display judge's reference points P_k (pre-actor.md "The reference points"): bit k of judge_have:
    // point k set; none set: the pre-actor rule is not run and every kept actor is a plain placement)
    uint32_t judge_have = 0;
    float judge_point[7][3] = {};
    // (the precomputed culling's base positions (pre-actor.md "Recipe: precomputed culling"): the camera's eye (pcc_have
    // false: no camera, the gate is off) and the player position M+0xac (pcc_player_have false: no second base position))
    bool pcc_have = false, pcc_player_have = false;
    float pcc_eye[3] = {}, pcc_player[3] = {};
    bool whole_map = false;          // (the notes: one line for all kept actors without a model, not one an actor)
    /// Actors the host places itself, after the bancs': the actor's model (as a banc actor's) at each world matrix
    struct Extra {
        std::string name;
        std::vector<std::array<float, 12>> world;
    };
    std::vector<Extra> extra;
};

struct MapDesc {
    std::string base;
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
    std::string banc_main;           // (Banc/<folder>/<file>: from the map's GameBancParam (Banc.Main), else <base>/<base>)
    // (the world's WorldParam name: GameBancParam WorldMgrName "Work/WorldMgr/WorldParam/<name>.game__wm__WorldParam.gyml",
    // $parent followed (its getter f_8083f640: the field at param +0x290, the parent's when the own is unset; f_8083b100
    // passes it to wm_world_param_select 0x803edb40). It is not always the map's name: CrumblingGanonCastle's is
    // GrumblingGanonCastle, DeathMountainCrater_Adult's DeathMountainCrater_Child. Empty: no file of the chain sets it
    // (the game then selects the name g_84c9e618 holds, not read))
    std::string world_param;
    // (GameBancParam SceneShadowSetting.IsEnableStaticDepthShadow, $parent followed: the gate of env 0x3e0..0x3ec, the
    // fade from the sun's mask to the bake (scene_env_procedural_update f_80494700: env 0x3e0..0x3ec))
    bool static_depth_shadow = false;
    // (GameBancParam SceneShadowSetting.IsEnableScreenSpaceShadow, the first file of the $parent chain that sets it)
    bool ss_shadow = false;
    // (the static depth shadow's box (C): SceneShadowSetting.ManualStaticDepthShadowAABBMin / Max, each the
    // first of the $parent chain that sets it; IsEnableAutoCalcSDShadowAABB: the game fits the box itself (how is not read))
    bool static_aabb_auto = false;
    // (SceneShadowSetting.CloudShadowFadeInStart / CloudShadowFadeInRange, each the first of the $parent chain that sets it;
    // the class defaults 0 / 0 (I): env 0x3d0 / 0x3d4 = start, 1 / range)
    float cloud_fade_start = 0, cloud_fade_range = 0;
    int static_aabb_have = 0;   // (bit 0 Min, bit 1 Max)
    float static_aabb[2][3] = {};
    // (the terrain: GameBancParam TerrainSceneName ($parent followed), and every banc actor whose name is a TerrainArc
    // folder with a scene file (the Deku Tree's floors InsideTheDekuTree_01..05, Kakariko's KakarikoVillage_02); and
    // TerrainSceneCategoryForBake (the bake files' adult / child pick: STOPGAP(terrain-bake-category)))
    std::vector<TerrainRef> terrain;
    uint32_t terrain_bake_category = 0;
    // (the bake streaming's inputs, bake_scene_stream_update 0x8083fba0 (light-probes.md "Recipe: which bake files
    // load"): GameBancParam WorldAabbMin / WorldAabbMax, integers at param +0x7c / +0x70 (getters f_8083fa70 /
    // f_8083fad0, the names by the visitor game_banc_param_visit 0x8083b7a4 / 0x8083b7e4), and IsEnableBakeTextureLOD at
    // param +0x350 (0x8083c6c0), each the first of the $parent chain that sets it; else the constructor's
    // (f_80fcebc0 0x80fcec14 and 0x80fcee2c: min (-100, -100, -100), max (100, 100, 100), false)
    int world_aabb_min[3] = {-100, -100, -100}, world_aabb_max[3] = {100, 100, 100};
    bool bake_texture_lod = false;
    // (the reference position, [[g_84c9f3e0]] vfunc +0x98 then +0x30(0): MapQuery::pcc_player, STOPGAP(bake-ref-player))
    bool bake_ref_have = false;
    float bake_ref[3] = {};
    // (GameBancParam RenderingMode, $parent followed: the enum's index by its table g_83f38bb0 (the parse f_80f5d470;
    // the field at param +0x2e4, getter f_8083f6a0), -1 when no file of the chain sets it. Taken as the graphics mode byte
    // [g_84e5e258]+0x2e5 (I: that byte comes from the env object's vfunc +0x180, f_803ed930 0x803edac4, whose read of
    // this field is not found; the four captures agree: Kokiri / Sage / Hyrule Field 0, the Deku Tree 1). The env cube's
    // cull far reads it (f_80ea2d60: 45 when 0, else 100), and so do the sun cascades' gate and env 0x4cc (zoo/main.cpp)
    int rendering_mode = -1;
    // (the projection shadows A and B (gsys_projection0 / 1; ubo_shadow_cascade_write f_80425950 -> ubo_projection_tex_write
    // 0x80426710; shadows.md "Recipe: the projection shadows"): GameBancParam EnvSetName -> gsys/EnvSetParam/<name>
    // ProjShadowA / ProjShadowB (the texture) and Shadow (ModelSceneShadowParam ProjectionShadow[0] / [1]: the projector's
    // name, density, bias) -> EnvObj's agl EnvObjMgrParam lists -> the agl ProjectorParam of that name (the projector's
    // view). The projector's defaults are its constructor's, f_80cfe580: ViewPos (0, 1000, 0), ViewAt (0, 0, 0.1), ViewUp
    // (0, 0, 1), Near 1, Far 10000 (0x80cfe7b4), Aspect 1 (0x80cfe804), Fovy 45 (0x80cfe840); the item's, f_80cf8f30:
    // BiasScale (1, 1), the rest 0 (Density's default: I, 1)
    struct ProjShadow {
        bool on = false;
        std::string env_set, texture, projector;
        float pos[3] = {0, 1000, 0}, at[3] = {0, 0, 0.1f}, up[3] = {0, 0, 1};
        float fovy_deg = 45, aspect = 1, near = 1, far = 10000;
        int type = 0;            // (ProjectorParam ProjType: 0 perspective (C); others not read)
        bool repeat = false;
        float density = 1, bias_rotate = 0, bias_scale[2] = {1, 1}, bias_trans[2] = {0, 0};
        std::string why;         // (off: why)
    } proj_shadow_a, proj_shadow_b;
    // (SSAO, pass_ssao_chain 0x802a0590's parameters: GameBancParam EnvSetName -> gsys/EnvSetParam/<name> Shadow -> ModelSceneShadowParam SSAO (the
    // $parent chain followed); why: off, or the file missing)
    SceneInputs::Ssao ssao;
    std::string ssao_why;
    uint32_t from_static = 0, from_dynamic = 0, without_model = 0;   // (placed actors by banc; kept actors with no model)
    uint32_t by_model_info = 0, by_file_name = 0;                    // (how the models were found)
    // (the pre-actor placements (UsePreActorRenderer with a model): displayed, left out by the gather (point 0 beyond
    // LoadRadius + UnloadRadiusOffset), left out by the display test (DisplayRadius); preactor_rule: false when no judge point)
    uint32_t preactor_shown = 0, preactor_not_gathered = 0, preactor_hidden = 0;
    bool preactor_rule = false;
    // (the precomputed culling: the active boxes (their ids), the placements its gate hid (gathered, then hidden before
    // the DisplayRadius test))
    std::vector<uint64_t> pcc_boxes;
    uint32_t preactor_pcc_hidden = 0;
    // (gathered pre-actor placements whose real actor exists (the presence judge): not gated by the precomputed culling)
    uint32_t preactor_real_actor = 0;
};

/// Reads the base map's bancs (romfs Banc/<banc_main>_Static and _Dynamic .bcett.byml.zs) and its GameBancParam chain.
/// An actor's model: its actor pack's ModelInfo (Pack/Actor/<actor>.pack.zs: the ActorParam's ModelInfoRef ->
/// Model/<ModelProjectName>.<FmdbName>.bfres.zs), else a model file named after the actor (Model/<anything>.<actor>.bfres.zs)
bool load_map(const Romfs& romfs, const MapQuery& q, MapDesc& out, std::string& error);

/// R = Rz Ry Rx (radians), then the scale per axis; the translation in the last column. (STOPGAP(euler-order) for rotations about more
/// than one axis: the scenes so far rotate about y only, which the capture's shape blocks confirm: Ry(+45 deg) =
/// [[c 0 s] [0 1 0] [-s 0 c]])
void srt_matrix(const float s[3], const float r[3], const float t[3], float out[12]);

/// The shape block's world offset (c4 member 5) of a model whose root translation is t, when the model has no material
/// entry with flag 0x200 (model +0x2fc bit 7, world_offset_zero false): model_world_matrix_set 0x802ce300 splits t into
/// 10 trunc(t / 10) (fcvtzs(t x 0.1f), times 1 / 0.1f) and the remainder; full: f_80828170 instead puts all of t in the
/// offset, when [[model+0x48]+0x70] bit 0 is set
void world_offset_split(bool full, const float t[3], float out[3]);

/// Whether a model's world offset stays zero: model_instance_setup gives a material entry flag 0x200 when its
/// r_nbake_cast_ao is "true" and the unit has IsBakeCaster (0x80514940..0x8051494c), when the unit has
/// IsForceEnableStaticDepthShadow or IsFarActor (+0x88 & 0x102000, 0x80514070..0x8051408c), or when its
/// gsys_priority_hint is "vr" (M+0x15b == 3, 0x80514970..0x8051497c); model +0x2fc bit 7 (the split) is set only when
/// no entry got it (0x80514f18..0x80514f4c). unit_flags: Placed::unit_flags
inline bool world_offset_zero(bool any_bake_cast_ao, bool any_priority_vr, uint32_t unit_flags) {
    return (any_bake_cast_ao && (unit_flags & 0x80000)) || (unit_flags & 0x102000) || any_priority_vr;
}

/// An agl DirectionalLightParam (or ProjectorParam) file as the light set stores it: DiffuseColor rgba (absent: (1, 1, 1,
/// 1), I: dir_chara_item has none and the captured env 0x580 is 10 x4), Intensity, Direction (normalised per view: in view
/// space when ViewCoordinate, else the world direction through the view's 3x3)
struct EnvLight {
    bool have = false;
    std::string name, path;
    float color[4] = {1, 1, 1, 1}, intensity = 0, direction[3] = {0, -1, 0};
    bool view_coordinate = false;
};

/// The light set at scene+0x9a8 (blocks-environment.md "Recipe: the procedural struct's light set"): env_light_set_fill
/// 0x8049c200 stores object i of the directional type range of the env set's first EnvObj list (agl EnvObjMgrParam Main) at
/// entry +0x00, +0x08, +0x10, +0x18 (i = 0..3), +0x30 (4), +0x20 (5), +0x28 (6), +0x38 (7), +0x40 (8) (C). The range: the
/// list's DirectionalLightParam and ProjectorParam files in order, the HemisphereLightParam left out (I: by the captured
/// words, Deku's env 0x480 is dir_add_spec's direction exactly and 0x470 its intensity). entry[k] is entry +8 k
struct LightSet {
    EnvLight entry[9];
    std::string list;   // (the EnvObjMgrParam file read)
};
bool read_light_set(const Romfs& romfs, const std::string& env_set, LightSet& out, std::string& why);

}  // namespace hr
