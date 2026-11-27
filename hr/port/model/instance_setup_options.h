// Verified against 0x80513984..0x80513a50, 0x8051404c..0x80514ce4 (and the loop's out-of-line blocks) by line on
// 2026-11-27: 1 deviation fixed
//
// Two fragments of model_instance_setup 0x805134c0 (not ported whole; see instance_setup_path_flags.h for the part
// after the material loop): the model's extent flag (0x80513984..0x80513a50) and the material loop
// (0x8051404c..0x80514ce4) that builds each material's info record flags (UnitInfo options +8) and the material
// set bits from the material's options by name. The loop's `occluder_allowed` output is the record_bit9_set input
// of instance_setup_occluder_flags.
//
// Not ported between and around them (C):
//   - 0x80513a54..0x80514048: the model-user-data lookups that write info +0x85..+0x87, +0x48.. and UnitInfo
//     bits 22, 23, 24 (and the scene-dependent early exits through 0x80513b0c).
//   - 0x80514cf0..0x80514db8: MaterialSetEntry::state bit 24 per material from UnitInfo bit 16 and the material's
//     [+0x88]+0x208 bit 12.
//   - Inside the loop, the view parameter sync on [unit+0x40] (hooked: instance_setup_view_param_sync):
//     0x80514990..0x805149b0, 0x80514ba8..0x80514c8c and its out-of-line blocks 0x805166f0, 0x80515c18..0x80515c3c,
//     0x80515ee4, 0x8051682c..0x80516858. Its inline stores go to [unit+0x40] and the shape items, which the rest of
//     the loop does not read (C); what the virtual calls it makes write is U.
#pragma once

#include <cstdint>

#include "port/model/instance_setup_path_flags.h"
#include "port/model/pass_bits_types.h"
#include "port/model/shape_item_init.h"

namespace hr::port::model {

// ---- the material resource (the option source) --------------------------------------------------------------------

/// A render-info dictionary entry (ResDic, 0x10 bytes; a patricia trie keyed on the name's bits)
struct ResDicEntry {
    int32_t ref_bit = 0;              // +0x00: bit index: byte (ref_bit >> 3) from the key's end, bit (ref_bit & 7)
    uint16_t children[2] = {};        // +0x04: the entry for bit 0 / bit 1
    const uint8_t* key = nullptr;     // +0x08: a ResString: u16 length at +0, the text at +2
};

/// The render-info dictionary: the root entry at +8, the others after it
struct ResDic {
    uint8_t unk_0[8] = {};            // +0x00: not read here
    ResDicEntry entries[1];           // +0x08: entries[0] is the root
};

/// [[res+0x10]]: the object holding the dictionary
struct RenderInfoDicOwner {
    const ResDic* dic = nullptr;      // +0x18
};

/// [src+0x18]: the material's render-info set
struct RenderInfoSet {
    const RenderInfoDicOwner* const* owner = nullptr;   // +0x10: a pointer to the owner's pointer
    const uint8_t* values = nullptr;                     // +0x40: byte offsets below are from here
    const uint16_t* value_counts = nullptr;              // +0x48: entry i (dictionary index - 1); 0: no value
    const uint16_t* value_offsets = nullptr;             // +0x50: entry i: the byte offset of the first value's
                                                         //   ResString pointer
};

/// [[material+0]+0x88]: the material resource the options and render infos are read from
struct MaterialResource {
    const RenderInfoSet* render_info = nullptr;   // +0x18
    const char* shading_name = nullptr;           // +0xc0: "Model", "TerrainGround", ...
    uint32_t shading_hash = 0;                    // +0xcc: ~crc32 of shading_name (see HashedName)
    uint8_t unk_15b = 0;                          // +0x15b: == 3: the info record gets kOccluderAllowed (meaning U)
    uint32_t unk_160 = 0;                         // +0x160: bits 0, 1, 2, 3, 5 read here (meaning U)
    uint32_t unk_208 = 0;                         // +0x208: bit 12 read by instance_setup_material_state
                                                  //   (instance_setup_user_data.h; meaning U)
};

/// A name with its hash ({text, length +8, ~crc32 +0xc}; g_84ca9eb8 / g_84ca9ec8)
struct HashedName {
    const char* text = nullptr;
    uint32_t length = 0;
    uint32_t hash = 0;
};
inline constexpr HashedName kShadingModel = {"Model", 5, 0x16545ddd};
inline constexpr HashedName kShadingTerrainGround = {"TerrainGround", 0xd, 0x6ce080d8};

// ---- the option names ---------------------------------------------------------------------------------------------

inline constexpr OptionName kOptionWaterVolume = {"o_water_volume", 0xe};                          // g_84caa018
inline constexpr OptionName kOptionWaterVolumeSurface = {"o_water_volume_surface", 0x16};          // g_84caa028
inline constexpr OptionName kOptionIndirectAfterOpa = {"o_indirect_after_opa", 0x14};              // g_84caa038
inline constexpr OptionName kOptionFarMaterial = {"o_far_material", 0xe};                          // g_84caa128
inline constexpr OptionName kOptionSoftedgeBlend = {"o_enable_softedge_blend_official", 0x20};     // g_84caa188
inline constexpr OptionName kOptionMaterialAttribute = {"o_material_attribute", 0x14};             // g_84caa098
inline constexpr OptionName kOptionVertexDeformation = {"o_enable_vertex_deformation", 0x1b};      // g_84caa108
inline constexpr OptionName kOptionVertexDeformationType = {"o_vertex_deformation_type", 0x19};    // g_84caa118
inline constexpr OptionName kOptionVertexDeformationShadowOnly = {
    "o_enable_vertex_deformation_dir_offset_shadow_only", 0x32};                                   // g_84caa148
inline constexpr OptionName kOptionBakeTexture = {"o_enable_bake_texture", 0x15};                  // g_84caa0d8
inline constexpr OptionName kOptionSpecialBehave = {"o_special_material_behave", 0x19};            // g_84caa078
inline constexpr OptionName kOptionWaterType = {"o_water_type", 0xc};                              // g_84caa088

inline constexpr OptionName kRenderCubeMapForce = {"r_cube_map_force", 0x10};                      // g_84ca9f58
inline constexpr OptionName kRenderIndirectWaterCopyFull = {"r_indirect_water_copy_full", 0x1a};   // g_84ca9fd8
inline constexpr OptionName kRenderIndirectXluCopyFull = {"r_indirect_xlu_copy_full", 0x18};       // g_84ca9fe8
inline constexpr OptionName kRenderPolygonOffsetForce = {"r_polygon_offset_force", 0x16};          // g_84ca9fb8
inline constexpr OptionName kRenderNbakeCastAo = {"r_nbake_cast_ao", 0xf};                         // g_84ca9fc8

/// The model's material parameter names (the engine passes a slot holding the text pointer)
inline constexpr const char* kParamForceIndoor = "p_force_indoor";    // g_84caa2e8
inline constexpr const char* kParamForceOutdoor = "p_force_outdoor";  // g_84caa2f8
inline constexpr const char* kParamBakeDevelop = "p_bake_develop";    // g_84caa308

// ---- the bits written ---------------------------------------------------------------------------------------------

/// ModelInfoRecord::flags (+0x08; the material loop zeroes it, then sets these)
namespace RecordFlag {
constexpr uint16_t kFarMaterial = MaterialShadowOption::kFarMaterial;     // bit 3: o_far_material
constexpr uint16_t kModelShading = MaterialShadowOption::kModelShading;   // bit 5: the shading is "Model"
constexpr uint16_t kWaterBehave = 1u << 6;        // o_special_material_behave "2" with o_water_type "1"
constexpr uint16_t kSpecialBehave5 = 1u << 7;     // o_special_material_behave "5"
constexpr uint16_t kSpecialBehave7 = 1u << 8;     // o_special_material_behave "7"
constexpr uint16_t kOccluderAllowed = ModelInfoRecord::kOccluderAllowed;   // bit 9
constexpr uint16_t kDeformShadowOnly = 1u << 11;  // o_vertex_deformation_type "3" with ..._dir_offset_shadow_only
}  // namespace RecordFlag

/// UnitInfo::flags (+0x88) bits the fragments read and write
namespace InfoFlag {
constexpr uint32_t kFarSource = 1u << 7;          // read and cleared by the extent flag (writer U)
constexpr uint32_t kForceOccluder = 0x102000;     // bits 13 (IsForceEnableStaticDepthShadow), 20 (IsFarActor)
constexpr int kBakeCasterBit = 19;                // IsBakeCaster: with r_nbake_cast_ao "true"
constexpr int kFarActorBit = 20;
constexpr uint32_t kFar = 1u << 21;               // the extent flag's result
constexpr uint32_t kWaterBehaveOnly = 1u << 17;   // some kWaterBehave material and no o_water_volume material
constexpr uint32_t kWaterVolume = 1u << 18;       // some material has o_water_volume
constexpr uint32_t kForceIndoor = 1u << 25;       // ActorInfo row (model_unit_actor_info_flags)
constexpr uint32_t kForceOutdoor = 1u << 26;
constexpr uint32_t kSpecialBehave7 = 1u << 31;    // some material has o_special_material_behave "7"
}  // namespace InfoFlag

// ---- inputs --------------------------------------------------------------------------------------------------------

/// model_instance_setup's x0 (the fields these fragments read)
struct InstanceSetupOptionContext {
    float far_extent = 0;              // +0x188: a model at least this large on its longest axis is far
    uint8_t bake_develop = 0;          // +0x194: == 1: p_bake_develop from o_enable_bake_texture, else 0.0
};

/// [[g_84c9e740]+0x1e8] (the gfx config; [sp+0x48])
struct GfxConfigOptions {
    uint32_t unk_e30 = 0;              // +0xe30: bit 0 or 1: occluder materials lose view flags 0, 1 (meaning U)
};

/// The material loop's results kept on the stack
struct MaterialLoopResult {
    uint32_t occluder_allowed = 0;     // [sp+0x20] bit 0: some record got kOccluderAllowed
    uint32_t deform_type0 = 0;         // [sp+0xc] bit 0: some material has o_vertex_deformation_type "0"
    uint32_t deform_type1 = 0;         // [sp+0x10] bit 0: some material has o_vertex_deformation_type "1"
};

// ---- hooks (engine functions not ported) --------------------------------------------------------------------------

/// Hook: material_option_string f_80516980 (material resource, &name): the option's text or null
const char* material_option_string(const MaterialResource* material, const OptionName* name);
/// Hook: the model's bounding box, model vfunc +0x2f0 (model, box, 0): min xyz then max xyz
void model_bounds_get(ModelUnitSetup& model, float* box, uint32_t arg);
/// Hook: the material count, vfunc +0xc8
int32_t model_material_count(ModelUnitSetup& model);
/// Hook: a material parameter's index or -1, vfunc +0xe0 (model, material, &name slot)
int32_t model_material_param_index(ModelUnitSetup& model, int32_t material, const char* const* name);
/// Hook: set a bool material parameter, vfunc +0x108 (model, material, param, value)
void model_material_param_bool_set(ModelUnitSetup& model, int32_t material, int32_t param, uint32_t value);
/// Hook: set a float material parameter, vfunc +0x128 (model, material, param, value in s0)
void model_material_param_float_set(ModelUnitSetup& model, int32_t material, int32_t param, float value);
/// Hook: 0x80514990..0x80514c8c: [[cfg+0xc80]] vfunc +0x28 compared with [unit+0x40]+0xe8; on a change its
/// h+0xf8 bit 10, +0xe8, every shape item's h+0x14 / h+0x16, then unit vfunc +0x2e0 (unit, 6, value, 0)
void instance_setup_view_param_sync(const GfxConfigOptions& config, ModelUnitSetup& unit);

// ---- the fragments -------------------------------------------------------------------------------------------------

/// The render-info lookup inlined in the loop: the first value of the material's render info `name`, a ResString
/// (u16 length, text at +2), or null when the material has no dictionary, no such entry, or no value (the
/// r_nbake_cast_ao copy skips the value count test: see the .cpp)
const uint8_t* material_render_info(const MaterialResource& material, const OptionName& name);

/// model_instance_setup 0x80513984..0x80513a50: the model's longest bounding box side against the setup's
/// far_extent; writes info +0x48..+0x80 (-1.0f each) and InfoFlag::kFar, returns the far flag ([sp+0x24])
uint32_t instance_setup_extent_flag(const InstanceSetupOptionContext& setup, ModelUnitSetup& model,
                                    uint8_t* info_bytes, uint32_t& info_flags);

/// model_instance_setup 0x8051404c..0x80514ce4: the material loop. model = x19, unit = its ModelUnit cast x25
/// (the same object when the cast returns its argument, U), model_set = [model+0x38], unit_set = [unit+0x38],
/// info = [[model+0x78]+0x18], info_flags = its +0x88, far = instance_setup_extent_flag's result
MaterialLoopResult instance_setup_material_options(const InstanceSetupOptionContext& setup,
                                                   const GfxConfigOptions& config, ModelUnitSetup& model,
                                                   PassMaterialSet& model_set, ModelUnitSetup& unit,
                                                   PassMaterialSet& unit_set, ModelInfo& info,
                                                   uint32_t& info_flags, uint32_t far);

}  // namespace hr::port::model
