// Verified against model_instance_setup 0x80513a54..0x80514048 (with its out-of-line blocks) and 0x80514ce8..0x80514db8 by line on 2026-11-27: 0 deviations fixed
//
// Two fragments of model_instance_setup 0x805134c0 (3303 instructions; not ported whole):
//   - 0x80513a54..0x80514048 (382 instructions with the out-of-line blocks 0x80515100..0x80515108,
//     0x80515350..0x8051538c, 0x80515430..0x8051546c, 0x80515684..0x80515688, 0x805156c0..0x805156dc,
//     0x805157b0..0x80515804, 0x805159e8..0x80515a10, 0x805160d0..0x805160d4, 0x805166f8..0x80516790): the ModelUnit
//     cast, the deviation mode from the shapes' vertex skin counts, and the eight look-ups in the bfres model's user
//     data dictionary that write the info object's LOD fields (model/unit_info_lod.h). It runs between
//     instance_setup_extent_flag and the material loop (instance_setup_options.h).
//   - 0x80514ce8..0x80514db8 (with 0x80515218..0x80515274, 0x80516270): after the material loop, the ModelUnit cast
//     again and MaterialSetEntry::state bit 24 per material: cleared on every material without info flag bit 16,
//     else set exactly when the material resource's +0x208 has bit 12 clear.
// The cast's guarded static init of the type object (0x80516314..0x80516348, 0x8051634c..0x80516380: g_84ca3050 =
// [g_84ca3060] + 0x10 once) is not ported (model_unit_type_cast's contract, setup_hooks.h).
//
// The user data names (the static inits 0x831ee520..0x831ee800 build {text, length} at g_84ca9ed8..g_84ca9f48):
//   has_only_cube_map_lod (present, any value)        -> info flags bit 22
//   disable_deviation (first value != 0)              -> deviation mode 3; also 3 when the mode is 2 and the LOD
//                                                        count (model +0x17) is at most 3 (only with the entry present)
//   lod_max_deviation                                 -> info +0x48.. (the first min(count, 15) values, when count >= 1)
//   lod_cube_map_level (first value, low byte)        -> info +0x85 (else the LOD count - 1)
//   lod_force_skinning_low_scale (first value != 0)   -> deviation mode 1 when it is 0
//   lod_ignore_low_resolutions_for_handheld           -> info flags bit 23 = (first value != 0)
//   lod_force_level_ride (first value, low byte)      -> info +0x86
//   lod_ignore_fovy_scale_timeline (first value != 0) -> info flags bit 24 set
// Inputs: the bfres model (file data); Q's deviation mode and flags as model_unit_actor_info_flags and the extent
// flag left them.
#pragma once

#include <cstdint>

#include "port/model/instance_setup_options.h"
#include "port/model/pass_bits_types.h"
#include "port/model/shape_item_setup_types.h"
#include "port/model/unit_info_lod.h"

namespace hr::port::model {

/// A user data name ({text, length}; the engine loads the length as a 32-bit word)
struct UserDataName {
    const char* text = nullptr;
    uint32_t length = 0;
};

inline constexpr UserDataName kUserHasOnlyCubeMapLod = {"has_only_cube_map_lod", 21};               // g_84ca9ed8
inline constexpr UserDataName kUserDisableDeviation = {"disable_deviation", 17};                    // g_84ca9f08
inline constexpr UserDataName kUserLodMaxDeviation = {"lod_max_deviation", 17};                     // g_84ca9ee8
inline constexpr UserDataName kUserLodCubeMapLevel = {"lod_cube_map_level", 18};                    // g_84ca9ef8
inline constexpr UserDataName kUserLodForceSkinningLowScale = {"lod_force_skinning_low_scale", 28}; // g_84ca9f18
inline constexpr UserDataName kUserLodIgnoreLowResHandheld = {
    "lod_ignore_low_resolutions_for_handheld", 39};                                                 // g_84ca9f28
inline constexpr UserDataName kUserLodForceLevelRide = {"lod_force_level_ride", 20};                // g_84ca9f38
inline constexpr UserDataName kUserLodIgnoreFovyTimeline = {"lod_ignore_fovy_scale_timeline", 30};  // g_84ca9f48

/// The skin count thresholds of the deviation mode
constexpr uint8_t kSkinHighAbove = 4;     // cmp w20, #4; b.hi
constexpr uint8_t kSkinLowFrom = 2;       // cmp w20, #2; hs
constexpr uint8_t kDisableMaxLodCount = 3;   // the LOD count compared (b.hi: above 3 keeps mode 2)

/// The ResDic look-up inlined eight times (the patricia trie walk, the length and memcmp test): the entry index
/// (0: not found; the root is entry 0). The user data is user_data[index - 1].
uint32_t user_data_find(const ResDic& dic, const UserDataName& name);

/// model_instance_setup 0x80513a54..0x80514048 (model = x19, Q = x28). Returns the ModelUnit cast of the model (x25),
/// or null, on which model_instance_setup returns at once (0x80513a7c -> 0x8051506c).
ModelUnitSetup* instance_setup_user_data(ModelUnitSetup& model, UnitInfoLod& info);

/// MaterialSetEntry::state bit 24 (MaterialState::kSummary40Bit)
constexpr uint32_t kMaterialStateBit24 = 1u << MaterialState::kSummary40Bit;
/// UnitInfo flags bit 16: the per-material form (meaning U; model_unit_actor_info_flags' field from bit 14, I)
constexpr int kInfoMaterialStateBit = 16;
/// MaterialResource::unk_208 bit 12: clear sets state bit 24 (meaning U)
constexpr uint32_t kResource208Bit12 = 1u << 12;

/// model_instance_setup 0x80514ce8..0x80514db8 (model = x19; info_flags = Q+0x88 as stored at 0x80514ce4, w21;
/// unit_set = [cast+0x38], re-read by the engine per material)
void instance_setup_material_state(ModelUnitSetup& model, PassMaterialSet& unit_set, uint32_t info_flags);

}  // namespace hr::port::model
