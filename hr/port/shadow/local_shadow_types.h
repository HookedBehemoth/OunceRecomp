// UNVERIFIED: not yet verified line by line
// The objects the local depth shadow ports read and write (light_camera.cpp, local_shadow_pass.cpp): the manager M
// (pass_local_shadow's a0, light_local_shadow_update's a0) and a light L (a light list entry's +0x10). Field models
// with the engine offsets in comments, not the engine's layout.
//
// M is the same object as model::LocalDepthShadow (model/unit_draw.h: [scene+0xba8] / [scene+0xcc0]). The model
// port knows it by its caster lists; this file knows it by the pass's reads. They are kept apart so that each port
// keeps its own object code (the precedent is shadow/depth_shadow_types.h).
#pragma once

#include <cstdint>

#include "port/shadow/types.h"

namespace hr::port::shadow {

/// A 4-lane vector as the code keeps it in a q register (row-major matrix rows)
struct Vec4 {
    float v[4] = {};
};

/// LocalShadowLight::flags (L+0x5f8, a 32-bit word the code changes with ldset / ldclr)
namespace LocalLightFlag {
constexpr uint32_t kEnabled = 1u << 0;           // clear: the box and the camera are not updated
constexpr uint32_t kBoxUpdated = 1u << 1;        // set by the box update (ldset 2)
constexpr uint32_t kDrawDepth = 1u << 2;         // the pass draws this light's depth map and resolve
constexpr uint32_t kDrawn = 1u << 3;             // set by the pass after the light (ldset 8)
constexpr uint32_t kNoBox4 = 1u << 4;            // set: the box is not updated (meaning U)
constexpr uint32_t kRangeExtend = 1u << 7;       // the min depth and the block's fade words take other values
constexpr uint32_t kOwnBias = 1u << 8;           // the casters' bias pair is L+0x7b0
constexpr uint32_t kNoBox9 = 1u << 9;            // set: the box is not updated (meaning U)
constexpr uint32_t kBox14 = 1u << 14;            // set: bit 15 is cleared and set again after the box (meaning U)
constexpr uint32_t kBox15 = 1u << 15;
constexpr uint32_t kWindBias = 1u << 17;         // with M's wind state: the casters' bias pair is M+0xad8
constexpr uint32_t kDepthSkip21 = 1u << 21;      // with M mode 2 and light type 8: the depth draw may be skipped
constexpr uint32_t kPixelDistFadeout = 1u << 23; // the resolve program's ENABLE_PIXEL_DIST_FADEOUT
}  // namespace LocalLightFlag

/// The light camera (a sead LookAtCamera at L+0x108)
struct LightCamera {
    uint64_t update_function = 0;    // [[L+0x108]+0x20]: the matrix update (inline when it is the LookAt default)
    float view[3][4] = {};           // +0x110..+0x13f: the view matrix, row-major 3×4
    float eye[3] = {};               // +0x140
    float at[3] = {};                // +0x14c
    float up[3] = {};                // +0x158
    double eye_d[3] = {};            // +0x168: the eye as doubles
    double at_d[3] = {};             // +0x180: the target as doubles
};

/// The light projection (a sead OrthoProjection at L+0x198)
struct LightProjection {
    uint64_t near_function = 0;      // [[L+0x198]+0x20]: getNear (inline when it reads +0x230)
    uint64_t far_function = 0;       // [[L+0x198]+0x28]: getFar (inline when it reads +0x234)
    uint64_t update_function = 0;    // [[L+0x198]+0x58]: the matrix update (inline when it is the ortho one)
    uint64_t rotate_function = 0;    // [[L+0x198]+0x60]: the device rotation (inline when it is the default)
    uint8_t dirty = 0;               // +0x1a0: 1 after the bounds; 0 after the update
    uint8_t unk_1a1 = 0;             // +0x1a1: 1 after the update; 0 after the rotation
    uint8_t flags = 0;               // +0x1a2: bit 0: near and far swap in the z row
    int8_t depth_mode = 0;           // +0x1a3: 0: z to -1..1, 1: z to 0..1, 2: the global mode word
    float matrix[4][4] = {};         // +0x1a4: the projection, row-major
    float rotated[4][4] = {};        // +0x1e4: the projection after the device rotation
    int32_t rotation = 0;            // +0x224: the device rotation (0..5)
    float rotate_scale = 0;          // +0x228
    float rotate_offset = 0;         // +0x22c
    float near_z = 0;                // +0x230: the view-space min z
    float far_z = 0;                 // +0x234
    float top = 0;                   // +0x238: the view-space max y
    float bottom = 0;                // +0x23c: min y
    float left = 0;                  // +0x240: min x
    float right = 0;                 // +0x244: max x
};

/// A local depth shadow light (L)
struct LocalShadowLight {
    LightCamera camera;              // +0x108
    LightProjection projection;      // +0x198
    float shadow_matrix[4][4] = {};  // +0x248: bias × P × V (world to the map), the block's cShadowMatrix
    float camera_box_min[3] = {};    // +0x288: the box's min (copied from +0x668)
    float camera_box_max[3] = {};    // +0x294: the box's max (copied from +0x674)
    float min_depth = 0;             // +0x2a0: far − near is at least this (L+0x7b8 on the default path)
    float direction[3] = {};         // +0x2a4: D, the light's travel direction
    uint64_t target_pop_function = 0;   // [[L+0x2b0]+0x28]: the depth target's pop (inline when it is the default)
    uint32_t map_texture_id = 0;     // +0x550: the depth map's texture id
    uint32_t handle_busy = 0;        // +0x5d4: ldapr; != 0: the handle is published by another path (U)
    int16_t map_sampler_id = 0;      // +0x5da: the depth map's sampler id
    uint64_t* handle_slot = nullptr; // +0x5e0: where the depth map's texture handle is published (null: none)
    uint8_t state = 0;               // +0x5f0: bit 1 cleared after the depth draw
    uint32_t flags = 0;              // +0x5f8: see LocalLightFlag
    float box_matrix[3][4] = {};     // +0x620: the map's box (the unit cube) to world, 3 rows
    float aabb_min[3] = {};          // +0x650: the casters' bounds (the box's source)
    float aabb_max[3] = {};          // +0x65c
    float box_min[3] = {};           // +0x668: the box (the bounds padded)
    float box_max[3] = {};           // +0x674
    float box_world_min[3] = {};     // +0x680: the box matrix's unit cube, world bounds
    float box_world_max[3] = {};     // +0x68c
    float sphere_position[3] = {};   // +0x6a4: the block's cSphereAoDampParam xyz
    uint32_t ao_upper_damp[2] = {};  // +0x6b4: the block's +0x148, +0x14c (copied as bits)
    float box_pad[3] = {};           // +0x6c4: added to the bounds' extent
    uint8_t* draw_marks = nullptr;   // +0x6d0: a byte array; byte [+0x6d8 − 1] cleared by the pass
    int32_t draw_mark_count = 0;     // +0x6d8
    float own_bias[2] = {};          // +0x7b0: the casters' bias pair with kOwnBias
    float height_damp_end = 0;       // +0x7cc: the block's +0x134
    float height_damp_start = 0;     // +0x7d0: the block's +0x130
    int32_t type = 0;                // +0x7e8: the light type (8, 0xb and 0xc take other paths)
    float fade_out_start = 0;        // +0x80c: the block's +0x150
    float fade_out_end = 0;          // +0x810: the block's +0x154
    int32_t pcf_type = 0;            // +0x844: PCF_TYPE
    uint32_t shadow_pcf_offset = 0;  // +0x84c: the block's +0x120, +0x124 (copied as bits)
    uint32_t ao_pcf_offset = 0;      // +0x850: the block's +0x128, +0x12c (copied as bits)
    float shadow_alpha = 0;          // +0x854: > 0: ENABLE_OUTPUT_SHADOW, the G write; the block's +0x138
    float ao_scale = 0;              // +0x858: the block's +0x158, draw_state_blend's s0
    float glass = 0;                 // +0x85c: != 0: GLASS_TRUTH_DISCARD; the block's +0x13c
    int32_t ao_type = 0;             // +0x860: OUTPUT_AO_TYPE; != 0: the B write
};

/// A pass list entry (M+0xb18 + 16 i)
struct LightPassListEntry {
    ViewElement* view = nullptr;     // +0x00: the casters' view element
    float* view_bias = nullptr;      // view+0x4d0: [0] = the bias pair's second word, [1] (+0x4d4) its first
    PassQueue* queue = nullptr;      // +0x08: the casters' pass queue
};

/// A light list entry ([M+0xab0] + 8 i points to it)
struct LightListEntry {
    int32_t light_index = 0;         // +0x08
    LocalShadowLight* light = nullptr;   // +0x10
};

/// The program variation options (one 0x28-byte record each, [obj+0x30] + 0x28 k)
struct ProgramOption {
    uint16_t stride = 0;             // +0x20: the option value's weight in the variation index
};

/// The resolve program set ([[M+0xa50]+8])
struct ResolveProgramSet {
    const void* program_0 = nullptr;     // +0x10: variation 0
    uint32_t variation_count = 0;        // +0x18: the variations from 1 (an index at or past it reads variation 1)
    const uint8_t* variations = nullptr; // +0x20: variation v at + (v − 1) × 0x170
    uint32_t option_count = 0;           // +0x28
    const ProgramOption* options = nullptr;   // +0x30 (an index at or past option_count reads option 0)
};

/// LocalShadowManager::flags (M+0xc0c, a 32-bit word; M+0xc0d bit 6 is bit 14)
namespace LocalManagerFlag {
constexpr uint32_t kResolve = 1u << 2;           // the resolve draw follows each light's depth draw
constexpr uint32_t kJitter = 1u << 14;           // ENABLE_ROTATE_JITTERING (with light type != 0xb)
constexpr uint32_t kPostPass = 1u << 15;         // with a6 bit 0: f_831e5990 after the lights
constexpr uint32_t kOff = 1u << 17;              // the pass returns
}  // namespace LocalManagerFlag

/// The manager M (the fields pass_local_shadow reads)
struct LocalShadowManager {
    const ResolveProgramSet* programs = nullptr;  // [M+0xa50]+8
    int32_t light_count = 0;                      // +0xaa8
    LightListEntry* const* lights = nullptr;      // +0xab0
    uint8_t wind_on = 0;                          // +0xad4: bit 0, with wind_mode 1: the wind bias
    float wind_bias[2] = {};                      // +0xad8
    uint32_t pass_list_count = 0;                 // +0xb10 (an index at or past it reads entry 0)
    LightPassListEntry* pass_list = nullptr;      // +0xb18
    float default_bias[2] = {};                   // +0xb4c
    uint8_t wind_mode = 0;                        // +0xbc8
    int32_t mode = 0;                             // +0xc08
    uint32_t flags = 0;                           // +0xc0c: see LocalManagerFlag
    int32_t lights_per_list_index = 0;            // +0xc60: index into g_83ca34e0 (the lights per pass list)
};

}  // namespace hr::port::shadow
