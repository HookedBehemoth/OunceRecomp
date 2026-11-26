// A zoo scene (--scene NAME): the actors an in-game zoo description places (games/oot/zoo/NAME.toml, the format
// tools/dump/make_zoo.py reads) and which of the base map's actors it keeps; the library loads the map (hr/map.h).
// For rendering the same scene the game drew in a capture of that overlay. A sample (games/oot/zoo/samples/NAME.toml,
// tools/dump/sample_from_run.py) adds the game's view: [capture] (the run and its frame), [camera] (the main view's
// matrices) and [environment] (the captured sun and exposure, for checks only: the library computes both from the files).
#pragma once

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "hr/map.h"
#include "hr/scene_inputs.h"

namespace hr {
class Romfs;
}

namespace zoo {

using Placed = hr::Placed;
using TerrainRef = hr::TerrainRef;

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
    float fovy = 0;   // (radians, the camera record's float: fovy_deg is that float in degrees, converted back in double)
    float view[12] = {}, inv_view[12] = {}, proj[16] = {}, view_proj[16] = {};   // (row-major, m0 as the game wrote it)
    hr::PlayerWind player_wind;      // ([player_wind]: env 0x23c..0x2ac; its position is look_at, env 0x230)
    // ([model_lod]: the instance LOD choice's captured inputs, hr::ModelLod. scene = [e20, e30, e36, d84, d88, d8c, d90,
    // max_level_dist_scale]; <model> = [q38, q3c, q84, kind, q88_bit5])
    bool have_model_lod = false;
    hr::ModelLod model_lod;
    bool have_look_at = false;
    float look_at[3] = {};           // (env 0x230: the camera's look-at point, above the player)
    // (the sun shadow's focus, the quality entry +0: the depth grid's measured depth as view_focus_smooth eased it
    // over frames (shadows.md "Recipe: the focus distance"): history state, a captured state input like EV'; NaN: none)
    float shadow_focus = std::numeric_limits<float>::quiet_NaN();
    // ([projection]: the projection shadow A's run-time state from c3 m5 / m6: item 0's bias translations +0x2c4 / +0x2d4
    // (BiasTrans, the wind scroll T, history; + 0.5 + scroll + swing) and its weight m6.x (STOPGAP(proj-a-weight)))
    bool have_proj_a = false;
    float proj_a_bias_w[2] = {}, proj_a_weight = 0;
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
    // ([placement]: the pre-actor display judge's reference points P_k (pre-actor.md "The reference points"), as the last
    // 'trav' update judged with: history state, a captured state input; bit k of judge_have: point k set)
    uint32_t judge_have = 0;
    float judge_point[7][3] = {};
    // ([placement] player: the player position the precomputed culling reads (M+0xac, stored by f_832c4c40 at
    // 0x832c62bc), a captured state input)
    bool have_player = false;
    float player[3] = {};
    float exposure_value = -1;       // (-log2 env 0x380 captured)
    // (env 0x38c: EV' as the game's adaptation left it at the present: history state, a captured state input like the
    // fluid's update count (docs/graphics/zoo-inputs.md); NaN: none)
    float exposure_value_adapted = std::numeric_limits<float>::quiet_NaN();
    // ([environment] scene_e20_bits: env 0x40c / 0x408, [scene+0xe20] bits 40 / 41 as the game left them (STOPGAP(scene-e20-bits):
    // their setters are untraced), a captured input)
    bool have_e20_bits = false;
    float e20_bits[2] = {};
    // ([volume_fog]: the fog's run-time state, the words volume_fog_update 0x80491580 writes from what earlier frames
    // summed: the SceneContext's +0x188 clock, +0x1c4 frame, +0x1f0 wind, +0x18c / +0x1ac z power (this
    // frame's, the previous), +0x1ec the height map's layer (the player's height picks it). STOPGAP(fog-state): the sample's
    // captured values; the zoo does not run the frames that sum them)
    bool have_fog_state = false;
    float fog_clock = 0, fog_wind[3] = {}, fog_zpow = 1, fog_zpow_last = 1;
    uint32_t fog_frame = 0;
    int fog_height_map_layer = 0;
    // ([env_words]: the environment block's words the game hands over: the caustics clock scene+0xd80 (history), the 0x2d0 table
    // (STOPGAP(env-2d0-table)), W's words (STOPGAP(wm-env-words)))
    bool have_env_words = false;
    float caustics_clock = 0;
    float table_2d0[32] = {}, wm_a08[20] = {}, wm_b7c[3] = {}, wm_9e0[8] = {};
    // (env 0x4cc: min([scene+0xdc4], [scene+0xdc8]), STOPGAP(shadow-strength): [scene+0xdc8]'s writer is not traced)
    bool have_shadow_strength = false;
    float shadow_strength = 1;
    // ([shadow]: whether the game drew the sun's cascades, STOPGAP(depth-shadow-gate) (hr::SunShadow::cascades))
    bool have_shadow_gate = false, dynamic_depth_shadow = true;
};

/// A scene: the description's own fields, and the map as the library loaded it (hr/map.h)
struct SceneDesc : hr::MapDesc {
    std::string name, start;
    std::string path;                // (the description's file)
    int hour = -1, minute = 0;       // (the clock the map loaded at; -1: none given)
    std::vector<std::string> keep;
    std::vector<std::string> flags;  // (game flags set (`flags = [...]`); the rest are false, a new save's; actors' Presence)
    bool sample = false;             // (a games/oot/zoo/samples/*.toml)
    SampleDesc s;
};

/// games/oot/zoo/<name>.toml, else games/oot/zoo/samples/<name>.toml; empty: neither exists
std::string scene_path(const std::string& name);

/// Reads the description (path), then the base map through hr::load_map with the description's keep list and flags,
/// the sample's judge points and the description's own actors
bool load_scene(const hr::Romfs& romfs, const std::string& path, SceneDesc& out, std::string& error);

}  // namespace zoo
