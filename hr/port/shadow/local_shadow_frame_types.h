// Verified against the reads of 0x8049dd94..0x8049e170 (with B207..B409), 0x831e67d0..0x831e68cc and 0x80255c18..
// 0x80256140 by line on 2026-11-27: 0 deviations fixed (offsets unchanged; comments added on the AABB vcall's box)
// The per-frame inputs of the local depth shadow's entry and box sources (local_shadow_entry.cpp,
// local_shadow_sources.cpp) that local_shadow_types.h does not model: the light words the box sources read or
// write (L+0x5fc.., +0x698, +0x7b8.., +0x7c8, +0x7f8, +0x82c..), the manager's environment words (M+0xac4..+0xaf0,
// +0xc34, +0xc50), the light-shadow config getters and the main camera's words. Field models with the engine
// offsets in comments, not the engine's layout.
#pragma once

#include <cstdint>

#include "port/shadow/local_shadow_types.h"

namespace hr::port::shadow {

/// LocalShadowLight::flags bits the box sources test that local_shadow_types.h does not name (L+0x5f8). The config
/// names are game::gfx::LocalDepthShadowParam's (component setup f_82e73160, field visitor f_82d7ca10).
namespace LocalLightSourceFlag {
constexpr uint32_t kSharpInDungeon = 1u << 10;   // IsDirBelow && IsSharpInDungeon (not read here)
constexpr uint32_t kDirLocalY = 1u << 11;        // IsDirLocalYInDungeon && !IsDirBelow: D = −(the actor's local y)
constexpr uint32_t kDirSet = 1u << 12;           // D = L+0x698 (set by f_82e74cc0's caller; which caller is U)
constexpr uint32_t kLengthInDungeon = 1u << 13;  // IsSetLengthInDungeon: with M mode 1 the min depth is L+0x7bc
constexpr uint32_t kAoFadeAboveCamera = 1u << 24;   // EnabeAoFadeAboveCamera (types 2 and 4 only)
constexpr uint32_t kForceDistanceFade = 1u << 30;   // IsForceEnableDistanceFade: the fade range is L+0x82c / +0x830
}  // namespace LocalLightSourceFlag

/// The light words the box sources read or write besides LocalShadowLight's
struct LocalShadowLightWords {
    float actor_rotation[3][3] = {};  // +0x5fc..+0x61f: the actor's 3×3 rotation, row-major (actor+0x328..+0x348,
                                      // copied by actor_model_state_update 0x800d9c00..); column 1 (+0x600, +0x60c,
                                      // +0x618) is the local y, column 2 (+0x604, +0x610, +0x61c) the local z
    float direction_set[3] = {};      // +0x698: D with kDirSet (f_82e74cc0 normalises it)
    float length = 0;                 // +0x7b8: Length (100.0 when IsDirBelow): the default min depth
    float length_in_dungeon = 0;      // +0x7bc: LengthInDungeon
    float distance_fade = 0;          // +0x7c8: written here (1.0, then the distance fades and the AO fade)
    float intensity = 0;              // +0x7f8: written here (the sun / wind / c34 intensity, meaning U)
    float distance_fade_start = 0;    // +0x82c: DistanceFadeStart
    float distance_fade_end = 0;      // +0x830: DistanceFadeEnd
};

/// The manager's and the frame's words the box sources read (light_local_shadow_update's a0 = M, a3, a5)
struct LocalShadowSourceFrame {
    int32_t mode_at_start = 0;        // w[M+0xc08] read at 0x8049dda8 (sp+0x50, w23): 0 outside dungeons (U)
    int32_t mode = 0;                 // w[M+0xc08] read again at each test (the same word unless another thread
                                      // writes it; the code reads it fresh)
    float sun_direction[3] = {};      // [M+0xc50]+0x198..+0x1a0: the default D
    float sun_intensity = 0;          // [M+0xc50]+0x178
    float unk_c34 = 0;                // M+0xc34: a 0..1 blend (> 0: the intensity path; meaning U)
    uint8_t unk_bc8 = 0;              // M+0xbc8: == 1 enables the M+0xac4 / +0xae0 overrides; bit 0 with +0xae8
    uint8_t unk_ac4 = 0;              // M+0xac4: bit 0 (with unk_bc8 == 1 and L bit 17): D = M+0xac8
    float unk_ac8[3] = {};            // M+0xac8..+0xad0: an override D
    uint8_t unk_ae0 = 0;              // M+0xae0: bit 0 (with unk_bc8 == 1 and L bit 17): the wind intensity path
    uint8_t unk_ae1 = 0;              // M+0xae1: == 1: intensity 1, D (−0, −1, −0)
    float unk_ae4 = 0;                // M+0xae4: the blend of D toward +y
    uint8_t unk_ae8 = 0;              // M+0xae8: bit 0 (with unk_bc8 bit 0): the fade range is M+0xaec / +0xaf0
    float unk_aec = 0;                // M+0xaec
    float unk_af0 = 0;                // M+0xaf0
    // The light-shadow config ([[M+0xc18]+0x150], game::gfx::ModelSceneEnvParam's light-shadow sub-object; the
    // getters f_804a07a0 / f_8049dc90 / f_8049dc30 return the object's word or its $parent's: field visitor
    // f_831b8070)
    float npc_fade_start = 0;         // NPCFadeStart (f_804a07a0)
    float npc_fade_end = 0;           // NPCFadeEnd (f_8049dc90)
    float z_dir_efficiency_in_dungeon = 0;   // ZDirEfficiencyInDungeon (f_8049dc30)
    // The frame (scene_env_procedural_update's call, hr/port/env_procedural_tail.cpp)
    float focus_position[3] = {};     // a5: x and z are read (the env's focus position `pos`)
    float camera_view[3][4] = {};     // a3+0xa8 (the camera record's view matrix, copied to a local camera object
                                      // and read back at 0x8049dd94..; row-major 3×4)
};

/// One caster model's bounds as f_831e65d0 reads them after the model's world-bounds update
struct CasterModelBounds {
    float sphere_center[3] = {};      // [m+0x60]+0x0..+0x8 (after vfunc +0x2e8 / its inline copy)
    float sphere_radius = 0;          // [m+0x60]+0xc
    uint16_t shape_count = 0;         // h[m+0x24]: 0: the AABB is all zero (no vcall)
    float aabb_min[3] = {};           // [[m]+0x2f0](m, box, 0): box +0x0..+0x8 (box = sp+0x18, set to (FLT_MAX ×3,
                                      // −FLT_MAX ×3) at 0x831e67d4 before the call; the vcall's output here)
    float aabb_max[3] = {};           // box +0xc..+0x14
};

/// The mask target words the pass entry takes the viewport size from (target object 1 = sp+0x400, copied from
/// [a2+0x48]: +0x40 → +0x48 ...)
struct LocalShadowTargetWords {
    uint16_t width = 0;               // sp+0x448 ([a2+0x48]+0x40)
    uint16_t height = 0;              // sp+0x44a ([a2+0x48]+0x42)
    uint16_t kind = 0;                // sp+0x452 ([a2+0x48]+0x4a): 3 takes the height unshifted
    uint8_t mip_shift = 0;            // sp+0x4de: 0 after the object's init (0x80255d58); whether the setup vcall
                                      // [[obj]+0x10] at 0x80255e64 writes it is U
};

/// The frame buffer object's rectangle (sp+0x298..+0x2ac)
struct LocalShadowFrameRect {
    float virtual_width = 0;          // sp+0x298
    float virtual_height = 0;         // sp+0x29c
    float viewport[4] = {};           // sp+0x2a0..+0x2ac: min x, min y, max x, max y
};

}  // namespace hr::port::shadow
