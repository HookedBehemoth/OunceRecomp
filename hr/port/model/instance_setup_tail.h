// Verified against model_instance_setup 0x805134c0, its block 0x80514f74..0x80515084 (with the out-of-line blocks
// 0x80515b70..0x80515c04, 0x80515de4..0x80515ed0, 0x80515f50..0x80515ff0, 0x80516050..0x805160cc,
// 0x805163bc..0x805166ec, 0x8051682c..0x80516858; 435 instructions), and f_80513080 0x80513080 (154 instructions,
// 0x80513080..0x805132e4, whole but the guarded static init of the cast's type object) by line on 2026-11-27:
// 1 deviation fixed (this comment: env is [[g_84c9e740]+0x1e8]). Differential test: tests/instance_setup_tail
// (f_80513080, the overrides and step 4; steps 1, 2 and 5 are calls of ported functions, read by line).
//
// The block runs after the occluder path flags (model/instance_setup_path_flags.h) and ends model_instance_setup.
// In order (model = the ModelUnit cast, x25; unit = x1, x19; the same object):
//   1. deform_type0 ([sp+0xc] bit 0): model_view_param_set (model, 3, setup + 0x1a0, 0) (0x80515f50).
//   2. deform_type1 ([sp+0x10] bit 0): model_view_param_set (model, 4, setup + 0x230, 0), inlined at 0x80515de4 (C:
//      the same loads, stores, count and get calls as f_80c55150; its vfunc +0x2e0 tail call is the blr at 0x80515ecc).
//   3. The scene overrides on the model file's name hash [[model+0xd8]+0x60]+0x3dc and name +0x3d0 (the name compared
//      with an inlined strcmp: equal pointers match, else bytes up to 0x400001 of them):
//        0xa6fb0c13 "Land_TempleOfTime_Inside_A_01": every shape item (vfunc +0x1e8 count, [model+0x158][i], no null
//          test) loses ItemPathFlag::kOccluder.
//        0xf2f11612 "Land_Gerudo_FortressRoom_A_01", 0x94bfdacc "Land_ShadowTemple_Room_A_14": the items whose shape
//          resource ([[model+0x100]+0x70·i]+0x48) has a listed name hash (+0x68c) and name (+0x680) lose kOccluder
//          (kGerudoShapes, kShadowTempleShapes).
//        0x806d7462 "Obj_Gerudo_SwitchShutter_A_05": h[model+0x10] bit 4 cleared.
//   4. When the shadow env's +0xe20 bit 1: model_cascade_mask_build ([env+0xb30], unit, the setup's box); then when
//      the info flags (Q+0x88) have 0xc000: every material's pass_flags bit 0 set (the set and the material marked as
//      by f_80519aa0), and with bit 15 f_805203f0 (unit, m, 0, 0.0) per material (vfunc +0xc8 count) and
//      model_unit_material_param_set_by_name (unit, 0.0, "p_shadow_alpha").
//   5. model_lod_table_write (setup, unit), f_80513080 (setup, unit).
//
// f_80513080 (setup, unit): set +0x18 = 0; a set with kMaterialSetRebuild gets model_shape_pass_bits_build, the bit
// cleared and every view cache's rebuild byte bit 0. unit+0x80 = setup + 8 when the set's summary has bit 5 or its
// pass_flags_any bits 0..6, else 0. Then, for the ModelUnit cast of unit (null: return), every shape item whose
// material resource has o_far_material (material_option_bool) or +0x15b == 3, or every item when the info flags have
// bit 20 (o_far_material still asked), gets +0x22 = (+0x22 & 0x3fff) | 0x8000 and its unit's view caches' bit 0.
//
// Inputs: the deform flags (MaterialLoopResult, model/instance_setup_options.h), the env's bit and quality (game
// logic), the box (the unit's vfunc +0x2f0 at 0x805139bc), the setup's address and LOD params, the info flags
// (model_unit_actor_info_flags), the model file's and shapes' names (file data).
#pragma once

#include <cstdint>

#include "port/model/instance_setup_options.h"
#include "port/model/lod_table_write.h"
#include "port/model/pass_bits_types.h"
#include "port/model/shape_item_setup_types.h"
#include "port/model/types.h"
#include "port/model/unit_info_lod.h"

namespace hr::port::model {

// ---- hooks (integration-defined) --------------------------------------------------------------------------------

/// f_805203f0 (x1 unit, w2 material, w3 flag, s0 value; x0 unused): not ported. Seen: f_80520520 (set, unit, m, -1),
/// MaterialSetEntry::state bit 22 = flag bit 0 (with the set and the material marked), and with MaterialFlag bit 9 or
/// the view entry's bit 4 clear and flags & 0x5c0 model_variant_flag_set (set, m, 4, value != 1, every view, value
/// clamped to [0, 1]) (meaning U)
void model_material_fade_set(PassUnit& unit, int32_t material, uint32_t flag, float value);
/// [[unit]+0](unit, g_84ca3050): the ModelUnit cast of the pass unit (model_unit_type_cast's contract, setup_hooks.h;
/// the type object's guarded init g_84ca3058 not ported)
PassUnit* pass_unit_model_cast(PassUnit& unit);
/// The unit's vfunc +0xc8: the material count
int32_t pass_unit_material_count(PassUnit& unit);

// ---- the names --------------------------------------------------------------------------------------------------

/// A scene override's model name and its hash ([[model+0xd8]+0x60]+0x3dc)
struct OverrideName {
    uint32_t hash = 0;
    const char* text = nullptr;
};
inline constexpr OverrideName kTempleOfTimeInside = {0xa6fb0c13, "Land_TempleOfTime_Inside_A_01"};   // 0x83cc98b4
inline constexpr OverrideName kGerudoFortressRoom = {0xf2f11612, "Land_Gerudo_FortressRoom_A_01"};   // 0x83e235d3
inline constexpr OverrideName kGerudoSwitchShutter = {0x806d7462, "Obj_Gerudo_SwitchShutter_A_05"}; // 0x83d07289
inline constexpr OverrideName kShadowTempleRoom14 = {0x94bfdacc, "Land_ShadowTemple_Room_A_14"};    // 0x83e1606c

/// The shapes that lose kOccluder (shape resource +0x68c hash, +0x680 name), tested in this order
inline constexpr OverrideName kGerudoShapes[2] = {
    {0x5ce913bb, "Wall__Mt_CmnTex_Map_GerudoFortressRoom_Interior_BrickRockWall_A_01"},     // 0x83cd56fd
    {0x7857cb7b, "Wall__Mt_CmnTex_Map_GerudoFortressRoom_Interior_BrickPlasterWall_A_01"},  // 0x83cbc576
};
inline constexpr OverrideName kShadowTempleShapes[3] = {
    {0xf37de166, "block_100__Mt_Rock_ShadowTemple_Wall_A_Blend_Moss"},   // 0x83de1a3c
    {0x41f16e66, "block_11__Mt_Rock_ShadowTemple_Wall_A"},               // 0x83ce2710
    {0x186048c4, "polySurface747__Mt_Wood_ShadowTemple_Trim_A_Moss"},    // 0x83cbc5bc
};

/// The inlined strcmp's byte limit (mov w, #1; movk #0x40, lsl #16)
constexpr uint32_t kNameCompareLimit = 0x400001;
/// h[model+0x10] bit 4, cleared for kGerudoSwitchShutter (UnitQueryFlag meaning U)
constexpr uint16_t kQueryFlagBit4 = 1u << 4;
/// Q+0x88: the bits that set every material's pass_flags bit 0, and the one that also fades them
constexpr uint32_t kInfoPassFlag0Bits = 0xc000;
constexpr uint32_t kInfoShadowAlphaBit = 1u << 15;
/// Q+0x88 bit 20: f_80513080 marks every shape item, not only the far ones
constexpr uint32_t kInfoAllItemsFar = 1u << 20;
/// ShapeItem +0x22: bits 0..13 kept, bit 15 set for a far item
constexpr uint16_t kItemFarKeep = 0x3fff;
constexpr uint16_t kItemFar = 0x8000;
/// MaterialResource::unk_15b == 3 counts as far in f_80513080
constexpr uint8_t kResource15bFar = 3;
/// PassMaterialSet::summary bit 5 or pass_flags_any bits 0..6: unit+0x80 = setup + 8
constexpr uint32_t kSummaryLinkBit = 1u << 5;
constexpr uint16_t kPassFlagsLinkMask = 0x7f;
/// The view parameter slots and the setup offsets of their values
constexpr int32_t kViewParamDeform0 = 3;
constexpr int32_t kViewParamDeform1 = 4;
constexpr uint64_t kSetupDeform0Value = 0x1a0;
constexpr uint64_t kSetupDeform1Value = 0x230;
constexpr uint64_t kSetupLinkOffset = 8;

/// The inlined strcmp (0x80514fbc..0x80515004 and its copies): true when the names are equal
bool override_name_equal(const char* a, const char* b);

// ---- the functions -----------------------------------------------------------------------------------------------

/// The block's inputs besides the unit
struct InstanceSetupTailInputs {
    uint64_t setup_address = 0;                   // x0 of model_instance_setup ([sp+0x68])
    const LodManagerParams* setup = nullptr;      // the same object, for model_lod_table_write
    UnitInfoLod* lod_info = nullptr;              // Q, for model_lod_table_write
    uint32_t deform_type0 = 0;                    // [sp+0xc] (MaterialLoopResult::deform_type0)
    uint32_t deform_type1 = 0;                    // [sp+0x10] (MaterialLoopResult::deform_type1)
    bool cascade_masks = false;                   // [env+0xe20] bit 1 (env = [sp+0x48] = [[g_84c9e740]+0x1e8], read at 0x8051351c)
    const ShadowQuality* quality = nullptr;       // [env+0xb30]
    const float* box = nullptr;                   // [x29-0x20], 6 floats (the unit's vfunc +0x2f0)
    uint64_t shadow_alpha_name = 0;               // the 8 bytes at [g_84caa1a8] ("p_shadow_alpha", f_810a63e0)
};

/// The scene overrides (step 3) on the ModelUnit view of the unit
void instance_setup_scene_overrides(ModelUnitSetup& model);

/// Step 4: model_instance_setup 0x80515028..0x8051504c with 0x80515b70..0x80515c04 and 0x80516050..0x80516078
void instance_setup_cascade_masks(PassUnit& unit, ModelUnit& mu, const InstanceSetupTailInputs& in);

/// model_instance_setup 0x80514f74..0x80515084. model, unit and mu are the one unit object as the three type models
/// read it.
void instance_setup_tail(ModelUnitSetup& model, PassUnit& unit, ModelUnit& mu, const InstanceSetupTailInputs& in);

/// f_80513080 0x80513080 (setup, unit)
void model_instance_setup_finish(uint64_t setup_address, PassUnit& unit);

}  // namespace hr::port::model
