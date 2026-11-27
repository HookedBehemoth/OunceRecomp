// The instance and camera records the per-view culls and the LOD choice share. Each struct mirrors one engine object;
// a field's engine offset is in its trailing comment. The ports take these structs as inputs and never read engine
// memory. Owners: "game logic" (written by the game's update, comes from a capture), "file" (a file's value),
// "port" (written by another port), "unknown" (writer not found).
//
// Verified layout (offsets against the readers' asm, 2026-11-27): Instance and InstanceViewRecord against
// cull_instances_view 0x8363c470 and the instance LOD choice 0x836b82e0; CameraRecord against cull_instances_view.
#pragma once

#include <cstdint>

namespace hr::port::cull {

struct InstanceViewRecord;
struct InstanceResource;

/// One instance of a model's instance set ([[model+0x48]+0x10][i]). Placement and the per-view results; the cull
/// writes the view records and the LOD nibbles, the game logic the rest.
struct Instance {
    InstanceViewRecord* view_records = nullptr;   // +0x08: one 0x40-byte record per view, view_records[view]
    uint64_t unk_10 = 0;                          // +0x10: copied to the visible entry +0 (meaning unknown)
    const InstanceResource* resource = nullptr;   // +0x18: the instance's model resource (the LOD reads its readiness)
    const float* world_sphere = nullptr;          // +0x28: the bounding sphere (x, y, z, r), world space
    uint32_t lod_nibbles = 0;                     // +0x6c: the per-view LOD, 4 bits per view (cull_instance_lod_nibble_store)
    uint32_t view_mask = 0;                       // +0x70: bit v set when the instance is in view v
    uint32_t unk_80 = 0;                          // +0x80: copied to the visible entry +0x20 (meaning unknown)
    uint16_t unk_84 = 0;                          // +0x84: a stride in the visible entry's index (meaning unknown)
    uint16_t flags = 0;                           // +0x86: see InstanceFlag
    uint16_t unk_88 = 0;                          // +0x88: bits 0..1 and 2..3 form the visible entry's index
    uint64_t unk_90 = 0;                          // +0x90: copied to the visible entry +8 when InstanceFlag::kEntryFrom90
};

/// Bits of Instance::flags (+0x86)
namespace InstanceFlag {
constexpr uint16_t kDraw = 1u << 0;            // the instance is drawn
constexpr uint16_t kContext = 1u << 3;         // the cull context's flag (meaning unknown)
constexpr uint16_t kLodChanged = 1u << 5;      // set when the stored LOD nibble changes
constexpr uint16_t kHasRecords = 1u << 6;      // the view records are valid
constexpr uint16_t kEntryFrom90 = 1u << 9;     // the visible entry's +8 comes from +0x90
}  // namespace InstanceFlag

/// An instance's record for one view (Instance::view_records[view], 0x40 bytes in the engine). The cull fills it
/// and the LOD choice reads and completes it.
struct InstanceViewRecord {
    const uint8_t* lod_source = nullptr;   // +0x00: &lod (the computed LOD), or a byte holding a forced LOD
    uint32_t visibility_mask = 0;          // +0x08: bit 0 the view, bits 5..8 the shadow cascades
    float screen_size = 0;                 // +0x0c: the projected size p = -(C.inv_tan_half_fovy · r) / z
    float view_depth = 0;                  // +0x10: the view-space z of the sphere's centre (negative in front)
    uint8_t lod = 0;                       // +0x14: the chosen LOD
    uint8_t occluder_bits = 0;             // +0x15: the occluder test's bits 1..2 (LodQuery::occluder_bits)
    uint8_t flags = 0;                     // +0x16: bit 0 keeps the stored LOD
    uint64_t unk_18 = 0;                   // +0x18: copied to the visible entry +0x10 (writer unknown)
    uint32_t unk_28 = 0;                   // +0x28: copied to the visible entry +0x18 (writer unknown)
};

/// Bits of InstanceViewRecord::visibility_mask
namespace ViewMask {
constexpr uint32_t kView = 1u << 0;
constexpr uint32_t kCascade0 = 1u << 5;              // bits 5..8: the shadow cascades
constexpr uint32_t kCascades = 0xfu << 5;
}  // namespace ViewMask

/// A view's camera record ([V + 0x18 + 8·k], k = b[[model+0x38]+0x22]); game logic (the camera, cull_view_setup)
struct CameraRecord {
    float side_planes[4][4] = {};   // +0x08..+0x47: the 4 side planes (nx, ny, nz, d), view space
    float view_rows[3][4] = {};     // +0xa8..+0xd7: the view matrix rows
    float near_distance = 0;        // +0x1c8
    float inv_tan_half_fovy = 0;    // +0x1e0: 1 / tan(fovy / 2)
};

}  // namespace hr::port::cull
