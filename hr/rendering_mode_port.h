// scene_rendering_mode_apply 0x80ea2840 on hr: libs' gsys::ApplySceneRenderingMode runs on the apply's hand-over
// (EB_RENDERING_MODE, hrhost/engine_blocks.h: the regions it reads and writes as at its entry, the engine's results of
// the calls the port takes as hooks, the same regions as at its tail call's entry). The engine runs the apply at a
// stage's setup, not per frame; its outputs stand until its next call, so hr takes them from the last call's block.
//
// What runs: the main body whole (the objects rebuilt from the entry regions, each pointer the body follows pointing at
// the rebuilt object). The tail call scene_banc_shadow_setting_apply 0x80839fc0 (gsys::ApplySceneBancShadowSetting)
// gets no stage parameter handle (f_809d7530): its parameter getters are not handed over yet, so it copies nothing, and
// hr takes none of its outputs. Check: every region after the run against the engine's at the tail call's entry,
// bitwise (libs is not bit-exact: a float region can differ in its last bits).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hr {

struct RenderingModeRun {
    bool ran = false;
    std::string why;                     // (not ran: why)
    int mode = -1;                       // b[G+0x2e5] at the call
    bool sky_have[2] = {};               // [S+0xc98], [S+0xca0]
    float sky_ground[2][4] = {};         // their +0xa48..+0xa54 after the apply
    bool cube_have = false;              // [L+0x30f0] (env_cube_cull_far_set writes nothing without it)
    float cube_far = 0;                  // its +0x14
    uint8_t cascades_on = 0;             // [[L+0x168]+0x4e0]
    float env_dc8 = 0;                   // [S+0xdc8] (env 0x4cc's second word)
    int regions = 0, regions_equal = 0;
    std::string differ;                  // the regions that differ (tag:index +first differing byte)
    int calls = 0;                       // the engine's call results the run consumed
    std::string hooks;                   // the parameter sets, in order (name-free: object, index, value)
};

/// Runs the port on the block; ran false (why) when the block is malformed or the replay does not match the engine's calls
RenderingModeRun rendering_mode_run(const std::vector<uint8_t>& block);

}  // namespace hr
