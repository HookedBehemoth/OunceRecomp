// Verified against model_instance_setup 0x80513a54..0x80514048, 0x80514ce8..0x80514db8, model_lod_table_write 0x80516d50 and f_8051a590 by line on 2026-11-27: 0 deviations fixed
//
// The LOD fields of the model unit's info object Q = [[unit+0x78]+0x18] (the object model_unit_actor_info_flags
// 0x80511b90 fills from the ActorInfo row): what model_instance_setup's user-data lookups
// (model/instance_setup_user_data.h) write and model_lod_table_write (model/lod_table_write.h) reads. Offsets are
// the engine's (trailing comments), not a memory layout.
//
// The same object elsewhere: model::UnitInfo (pass_bits_types.h: options, flags), model::ModelInfo
// (instance_setup_path_flags.h: the records), the info bytes of instance_setup_extent_flag (instance_setup_options.h:
// +0x48..+0x80, flags). The final pass merges them.
//
// Owners: "port" (f_8051a590's defaults, model_unit_actor_info_flags and model_instance_setup, from the ActorInfo row
// and the bfres model's user data: file data), except env_lod_mode and the controller coefficients (model_probe_point_update 0x8050d9f0, from the
// actor's environment block and model controller parameters: game logic; model/probe_point_update.h).
#pragma once

#include <cstdint>

namespace hr::port::model {

/// Bits of UnitInfoLod::flags (+0x88) the LOD code reads and writes (the others: instance_setup_options.h InfoFlag,
/// pass_bits_types.h UnitInfoFlag)
namespace LodInfoFlag {
constexpr uint32_t kLodTableGate = 0x20000001;   // model_lod_table_write runs when (flags & this) == bit 0 (the
                                                 //   writers: model_unit_actor_info_flags 0x80511c64 bit 0, 0x80511d20
                                                 //   bit 29; meaning U)
constexpr int kLodTableRampBit = 5;              // the table's distance from the ramp form (writer U)
constexpr int kOnlyCubeMapLodBit = 22;           // user data "has_only_cube_map_lod" present (any value)
constexpr int kIgnoreLowResHandheldBit = 23;     // user data "lod_ignore_low_resolutions_for_handheld" != 0
constexpr int kControllerCoefsBit = 6;          // set with +0x40 / +0x44 by model_probe_point_update (readers U)
constexpr int kWaterFogTypeBit = 18;            // shape_block_lod_seed_write reads the BYML "WaterFogType" (writer U)
constexpr int kIgnoreFovyTimelineBit = 24;       // user data "lod_ignore_fovy_scale_timeline" != 0 (the LOD
                                                 //   choice's fovy timeline: Q+0x8b bit 0)
}  // namespace LodInfoFlag

/// Q+0x87, the deviation mode (meaning by its writers; its readers are not traced here)
namespace DeviationMode {
constexpr uint8_t kNone = 0;
constexpr uint8_t kSkinLow = 1;       // some shape's vertex skin count is 2..4, or "lod_force_skinning_low_scale" != 0
constexpr uint8_t kSkinHigh = 2;      // some shape's vertex skin count is above 4
constexpr uint8_t kDisabled = 3;      // "disable_deviation" != 0 (or kSkinHigh with a LOD count of 3 or less); kept
}  // namespace DeviationMode

constexpr int kMaxDeviationCount = 15;   // Q+0x48..+0x80

/// Q+0x18: one per material (0xc bytes; f_8051a590 sets {1.0, 0, 0}; the same records as instance_setup_path_flags.h
/// ModelInfoRecord, flags at +8)
struct UnitInfoMaterial {
    float unk_0 = 0;                     // +0x00: 1.0
    uint32_t unk_4 = 0;                  // +0x04: 0
    uint16_t unk_8 = 0;                  // +0x08: 0
};

/// Q = [[unit+0x78]+0x18], the LOD fields and the fields its constructor f_8051a590 (model/unit_info_create.h)
/// stores (0x98 bytes)
struct UnitInfoLod {
    uint64_t vtable = 0;                 // +0x00: 0x84babf30
    uint64_t unk_8 = 0;                  // +0x08: [g_84c9dad0]
    int32_t material_count = 0;          // +0x10: the model's material count when the array is allocated
    UnitInfoMaterial* materials = nullptr;   // +0x18
    float display_radius = 0;            // +0x20: R, the ActorInfo row's DisplayRadius (-1 without a row); 0 at
                                         //   construction
    float half_diagonal = 0;             // +0x24: r, half the row's model AABB diagonal; 0 at construction
    int32_t unk_28 = 0;                  // +0x28: -1 at construction
    uint32_t unk_2c = 0;                 // +0x2c: 0
    int32_t unk_30 = 0;                  // +0x30: -1
    float lod_distance = 0;              // +0x34: D, model_lod_table_write's result; 0 at construction
                                         //   (+0x38 not written by the constructor)
    uint8_t unk_3c = 0;                  // +0x3c: 0
    float lod_start_dist_coef = 0;       // +0x40: 1.0; BYML GameModelController_LodStartDistCoef
                                         //   (block/lod_seed_write.h; model/probe_point_update.h the same
                                         //   key from the model controller parameters)
    float lod_max_level_dist_scale = 0;  // +0x44: 1.0; BYML GameModelController_LodMaxLevelDistScale
    float max_deviation[kMaxDeviationCount] = {};   // +0x48..+0x80: 0 at construction, -1.0 each
                                                    //   (instance_setup_extent_flag), then
                                                    //   user data "lod_max_deviation"'s first values
    uint8_t unk_84 = 0;                  // +0x84: 0xff at construction
    uint8_t cube_map_level = 0;          // +0x85: the LOD count - 1, or user data "lod_cube_map_level"; 0xff at
                                         //   construction
    uint8_t force_level_ride = 0;        // +0x86: user data "lod_force_level_ride"; 0xff at construction
    uint8_t deviation_mode = 0;          // +0x87: see DeviationMode; 0 at construction
    uint32_t flags = 0;                  // +0x88: see LodInfoFlag; 0 at construction
    uint8_t unk_8c[4] = {};              // +0x8c..+0x8f: 0
    int32_t unk_90 = 0;                  // +0x90: -1 at construction
    int32_t env_lod_mode = 0;            // +0x94: 1 or 2 pick model_lod_table_write's offset scale; written by
                                         //   model_probe_point_update (its environment node +0x78); 0 at
                                         //   construction
};

}  // namespace hr::port::model
