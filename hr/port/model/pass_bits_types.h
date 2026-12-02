// Verified (the offsets the four functions load and store) against 0x805100d0 .. 0x805108c8, 0x80518e00 .. 0x80518f64, 0x8051f560 .. 0x805203e0 by line on 2026-11-27: 0 deviations fixed
//
// The engine objects the model's pass bits and cascade masks read and write: the shadow quality object, the model
// unit, its material set ([unit+0x38]) with the per-material and per-(material, view) entries, the unit's info object
// and its per-material shadow options, and the shape items. Shared by model/variant_flag.h, model/shape_pass_bits.h and
// model/cascade_mask.h. Each struct holds only the fields those three read or write; offsets are the engine's.
//
// The same engine objects elsewhere, each port keeping the layout it was verified with:
//   PassMaterialSet = render::ShapePassBits (render/cull_cpu_shapes_types.h), cull::ModelCullParams and
//   cull::CubeModelParams (cull/types.h), model::ModelResource (model/unit_draw.h); MaterialSetEntry is the one type
//   for the 0x14-byte material entries (model/unit_draw.h's ModelResource uses it); PassShape = model::ModelShape
//   (model/unit_draw.h) and the shape def /
//   ShapeItemObject (model/shape_item_setup_types.h); ViewParamMaterial is block::Material (block/types.h) seen with the
//   shading's +0x88.
//
// Owners: "file" (the model's resources), "port" (written by the ports here or by model_instance_setup 0x805134c0,
// not ported), "game logic" (the game's update; from a capture), "U" (writer not found).
#pragma once

#include <cstdint>

#include "port/block/types.h"

namespace hr::port::model {

struct PassUnit;
struct PassShape;
struct MaterialResource;   // model/instance_setup_options.h

// ---- the shadow quality object -------------------------------------------------------------------------------------

/// Bits of ShadowQuality::flags (+0x24; sun_shadow_quality_ctor 0x80ddda00 sets 0x01501e40: bits 12, 20, 22, 24 set,
/// bit 8 clear)
namespace ShadowQualityFlag {
constexpr uint32_t kThreeCascades = 1u << 8;      // the last cascade is 2 (clear: 3)
constexpr uint32_t kOptionNoCast = 1u << 12;      // MaterialShadowOption::kNoCast takes effect
constexpr uint32_t kPerShape = 1u << 20;          // the per-shape test of MaterialShadowOption::kModelShading
constexpr uint32_t kPerShapeClass1 = 1u << 22;    // per-shape materials of state class 1 lose the last cascade
constexpr uint32_t kPerShapeBox = 1u << 24;       // the per-shape test uses the shapes' union box (clear: each
                                                  // shape's sphere diameter)
}  // namespace ShadowQualityFlag

/// ShadowQuality::flags_8a bit 0: far actors cast and MaterialShadowOption::kFarModelMaterial is ignored (sun_shadow_quality_ctor
/// clears the byte; other writers U)
constexpr uint8_t kShadowQualityFarActors = 1u << 0;

/// The cascade count the thresholds cover (k = 0..3)
constexpr int kQualityCascades = 4;

/// q = [env+0xb30], the shadow quality object (0x138 bytes; sun_shadow_quality_ctor 0x80ddda00). Owner: game logic
/// (sun_shadow_quality_reset 0x80ea27b0 sets the thresholds, the quality update f_80ea2840 may change them).
struct ShadowQuality {
    uint8_t unk_20 = 0;              // +0x20: the reset's argument; == 1 with UnitInfoFlag::kAllCascades: all cascades
                                     //        (meaning unknown)
    uint32_t flags = 0;              // +0x24: see ShadowQualityFlag
    /// +0x28 + 0x14·k: cascade k needs an extent >= this (the reset: 0.05, 0.05, 1.0, 50.0)
    float min_extent[kQualityCascades] = {};
    /// +0x2c + 0x14·k: or, per shape, a ratio to the model's extent >= this (the reset: 0.02, 0.04, 1.0, 0.16)
    float min_ratio[kQualityCascades] = {};
    uint8_t flags_8a = 0;            // +0x8a: see kShadowQualityFarActors
};

// ---- the material set ([unit+0x38]) --------------------------------------------------------------------------------

/// Bits of MaterialSetEntry::state (+0x00; written by model_shape_flags_from_material 0x80518380, port). Most have no
/// known meaning; they are named by what the pass bits make of them.
namespace MaterialState {
constexpr uint32_t kCastMask = 0x3;          // bits 0..1: the view entries get cast byte kStaticCast; the cascade
                                             //   mask build skips the material
constexpr uint32_t kSkipCascades = 1u << 3;  // the cascade mask build clears its cast flags
constexpr uint32_t kDrawClear = 0xa;         // bits 1, 3: the view entries' draw flags keep only 0x1a
constexpr uint32_t kSummary20 = 0xc;         // bits 2..3: PassMaterialSet::summary kSummaryBit5 (cull::kMaterialCastsIntoCube)
constexpr int kSummary2Bit = 4;              // PassMaterialSet::summary bit 1; pass bit 29
constexpr int kSummaryExcludedBit = 6;       // byte 0 bit 6: no summary; pass bit 30
constexpr int kCasterClassBit = 12;          // class 2..5: the view entries get a cast byte
constexpr int kSummary40Bit = 24;            // PassMaterialSet::summary bit 6
}  // namespace MaterialState

/// Bits of MaterialSetEntry::flags (+0x04)
namespace MaterialFlag {
constexpr uint32_t kRebuild = 1u << 1;       // rebuild this material's pass bits (cleared by the build)
constexpr uint32_t kSummary8 = 1u << 0;      // PassMaterialSet::summary bit 3
constexpr uint32_t kPositiveParam = 1u << 2; // a view parameter <= 0 still sets draw flag 0x4
constexpr uint32_t kSummary10 = 1u << 3;     // PassMaterialSet::summary bit 4
constexpr int kPassFirstBit = 6;             // bits 6..17: pass bits 17..28, summary bits 7..18
constexpr int kPassLastBit = 17;
}  // namespace MaterialFlag

/// A material's entry, PassMaterialSet::materials + 0x14·k (0x14 bytes)
struct MaterialSetEntry {
    uint32_t state = 0;        // +0x00: see MaterialState (port)
    uint32_t flags = 0;        // +0x04: see MaterialFlag (port)
    uint32_t pass_bits = 0;    // +0x08: written by model_shape_pass_bits_build
    uint16_t pass_flags = 0;   // +0x0e: PassMaterialSet::pass_flags_any is their OR (port); bit 1 a local light's caster,
                               // bit 2 a local depth shadow caster, bit 5 [scene+0xb08]'s list
    uint8_t state_class = 0;   // +0x10: bits 0..2 the class the pass bits switch on (port)
    uint8_t cascade_mask = 0;  // +0x12: bits 0..3 the cascades the material casts into (model_cascade_mask_build)
};

/// Bits of MaterialViewEntry::flags (+0x00), set and cleared by model_variant_flag_set (flag n is bit n)
namespace ViewEntryFlag {
constexpr uint32_t kCastMask = 0x3;          // bits 0..1: the entry gets a cascade cast byte (I: bit 0 the dynamic
                                             //   shadow cast in this view; model_cascade_mask_build owns bit 0)
constexpr int kParamCast = 0;                // the flag model_cascade_mask_build writes
constexpr int kFarCast = 1;                  // the second flag the far-actor case clears
constexpr int kDrawClearBit = 1;             // also clears the draw flags to 0x1a
constexpr int kPassBit2Bit = 3;              // copied into pass bit 2 (class 0/1)
constexpr int kTranslucentBit = 4;           // with a parameter < 1 (or <= 0 and MaterialFlag::kPositiveParam): draw
                                             //   flag 0x4 (meaning unknown)
constexpr int kPass0Bit = 2;                 // sets pass bit 0 (class 0/1)
constexpr int kPassFirstBit = 5;             // bits 5..16: pass bits 17..28
constexpr int kPassLastBit = 16;
}  // namespace ViewEntryFlag

/// MaterialViewEntry::cast_bits
namespace CastBits {
constexpr uint8_t kCascadeMask = 0xf;        // bits 0..3: the cascades (ViewMask bits 5..8 in the cull)
constexpr uint8_t kStaticCast = 0x10;        // cull::ViewCullBit::kMaskBit9Bit (I: the static depth shadow)
constexpr uint8_t kCascades = 0x20;          // cull::ViewCullBit::kCascadesBit: the cascade tests run
}  // namespace CastBits

/// A material's entry in view v, PassMaterialSet::views + 0xc·(k · view_count + v) (0xc bytes)
struct MaterialViewEntry {
    uint32_t flags = 0;        // +0x00: see ViewEntryFlag (port)
    uint8_t draw_flags = 0;    // +0x04: written by the pass bits (bits 0..4; meaning unknown)
    uint8_t cast_bits = 0;     // +0x05: see CastBits; PassMaterialSet::cull_bits is their OR
    uint32_t pass_bits = 0;    // +0x08: the material's pass bits refined for the view
};

/// PassMaterialSet::flags (+0x21) bit 0: the set changed (render::ShapePassFlag::kRebuild)
constexpr uint8_t kMaterialSetRebuild = 1u << 0;

/// The view caches' stride and their rebuild byte (render::kViewCacheSize / kViewCacheFlagsOffset)
constexpr uint64_t kViewCacheStride = 0x78;
constexpr uint64_t kViewCacheRebuildOffset = 0x74;

/// [unit+0x38], the model unit's material set (material_set_build 0x80516f10 allocates it). Owner: port.
struct PassMaterialSet {
    uint8_t* view_caches = nullptr;          // +0x00: view_count entries of kViewCacheStride bytes
    MaterialSetEntry* materials = nullptr;   // +0x08: material_count entries
    MaterialViewEntry* views = nullptr;      // +0x10: material_count · view_count entries
    uint32_t unk_18 = 0;                     // +0x18: cleared by f_80513080 (meaning U)
    uint16_t material_count = 0;             // +0x1c
    uint8_t view_count = 0;                  // +0x20
    uint8_t flags = 0;                       // +0x21: see kMaterialSetRebuild
    uint32_t summary = 0;                    // +0x24: the OR over the materials (cull::ModelCullFlag: bit 1 second
                                             //        camera, bit 2 keep empty; bit 5 the cube cull)
    uint16_t pass_flags_any = 0;             // +0x2a: the OR of MaterialSetEntry::pass_flags
    uint32_t cull_bits = 0;                  // +0x2c: the OR of MaterialViewEntry::cast_bits (cull::ModelCullParams)
    uint8_t cascade_mask_any = 0;            // +0x30: the OR of MaterialSetEntry::cascade_mask
};

// ---- the unit's info and the per-material shadow options -----------------------------------------------------------

/// Bits of MaterialOptions::shadow (+0x08; the material loop of model_instance_setup zeroes the word and sets bits 3,
/// 5, 6..9, 11 from the material's options by name: instance_setup_options.h RecordFlag; the writers of bits 0..2, 4
/// are U)
namespace MaterialShadowOption {
constexpr uint16_t kAllCascades = 1u << 0;   // every cascade
constexpr uint16_t kLastOnly = 1u << 1;      // only the last cascade
constexpr uint16_t kNotLast = 1u << 2;       // not the last cascade
constexpr uint16_t kFarMaterial = 1u << 3;   // o_far_material
constexpr uint16_t kNoCast = 1u << 4;        // no cascade (with ShadowQualityFlag::kOptionNoCast)
constexpr uint16_t kModelShading = 1u << 5;  // the shading is "Model": the cascade mask's per-shape test (with
                                             //   ShadowQualityFlag::kPerShape)
constexpr uint16_t kFarModelMaterial = kFarMaterial | kModelShading;   // 0x28, both: no cast (unless
                                                                       //   kShadowQualityFarActors)
}  // namespace MaterialShadowOption

/// A material's options, UnitInfo::options + 0xc·k (0xc bytes)
struct MaterialOptions {
    uint16_t shadow = 0;   // +0x08: see MaterialShadowOption
};

/// Bits of UnitInfo::flags (+0x88; model_unit_actor_info_flags 0x80511b90 writes bits 0, 11, 13, 14, 16, 19, 20, ...)
namespace UnitInfoFlag {
constexpr uint32_t kAllCascades = 1u << 7;   // with ShadowQuality::unk_20 == 1: every cascade (writer U)
constexpr uint32_t kFarActor = 1u << 20;     // the ActorInfo's IsFarActor
}  // namespace UnitInfoFlag

/// [[unit+0x78]+0x18], the unit's info object (model_unit_actor_info_flags' a0). Owner: port (model_instance_setup).
struct UnitInfo {
    uint32_t option_count = 0;                 // +0x10: an index at or past it reads options[0]
    const MaterialOptions* options = nullptr;  // +0x18
    uint32_t flags = 0;                        // +0x88: see UnitInfoFlag
};

// ---- the unit's materials (the view parameter) ---------------------------------------------------------------------

/// [shading+0x88]: the shading's cached parameter indices (writer U: a by-name lookup at load, I)
struct ShadingParamCache {
    int16_t view_param = -1;   // +0x0c: the index of the per-view parameter in the shading's table, or -1 (name U)
    uint8_t flags_15d = 0;     // +0x15d..+0x209: option bytes f_80519aa0 copies into MaterialSetEntry::state
    uint8_t flags_160 = 0;     //   (libs gsys::PassUnit::GetMaterialStateOption; names and writer U)
    uint8_t flags_161 = 0;
    uint8_t flags_208 = 0;
    uint8_t flags_209 = 0;
};

/// [material+0], the material's shading data (block::MaterialShading with +0x88)
struct ViewParamShading {
    const block::ParamTable* const* table = nullptr;   // +0x10: a pointer to the table's pointer
    const ShadingParamCache* params = nullptr;         // +0x88
};

/// A unit material (0x80 bytes: unit+0x108 + 0x80·k, or [[unit+0x110] + 8·k]); block::Material
struct ViewParamMaterial {
    const ViewParamShading* shading = nullptr;   // +0x00
    const uint8_t* values = nullptr;                // +0x48: the value store
};

// ---- the shape items -----------------------------------------------------------------------------------------------

/// shape_item_sphere_get 0x83607630, the shape items' default vfunc +0x40 (inlined; g_84cb5d80 holds it)
constexpr uint64_t kShapeSphereGetDefault = 0x83607630;

/// [unit+0x100] + 0x70·i: a shape's record (0x70 bytes)
struct ShapeRecord {
    const float* world_sphere = nullptr;   // +0x38: x, y, z at +0..+8, the radius at +0x10 (+0xc not read)
};

/// PassShape::flags (+0x22) bits 14..15: the shape's kind from its material's class (written by the pass bits)
constexpr uint16_t kShapeKindMask = 0xc000;
constexpr uint16_t kShapeKindKeep = 0x3fff;

/// A shape item, [[unit+0x158] + 8·i] (the shape getter's result). Owner: port.
struct PassShape {
    uint64_t sphere_get = kShapeSphereGetDefault;   // the vtable's +0x40 (guest code address)
    PassUnit* unit = nullptr;                       // +0x08: the shape's model unit (may be null for the pass bits)
    uint16_t record = 0;                            // +0x18: the index into the unit's shape_records
    uint16_t material = 0;                          // +0x1a: the material index
    uint16_t flags = 0;                             // +0x22: see kShapeKindMask
    const MaterialResource* material_resource = nullptr;   // +0x70: [[material]+0x88] (ShapeItemObject::binding_query_arg)
};

// ---- the model unit ------------------------------------------------------------------------------------------------

/// The unit's default vfuncs the pass bits inline (guest code addresses; g_84ca30e8 / g_84ca30f8 / g_84ca3100)
constexpr uint64_t kUnitViewParamDefault = 0x80d12740;    // +0x190: f_80d12740, the per-view parameter
constexpr uint64_t kUnitShapeCountDefault = 0x80517330;   // +0x1e8: model_shape_item_count
constexpr uint64_t kUnitShapeGetDefault = 0x80517340;     // +0x1f0: model_shape_item_get
constexpr uint64_t kUnitMaterialFlagDefault = 0x835b9f70; // +0x230: f_835b9f70 (g_84ca3118), inlined by f_80519aa0

/// The ModelUnit (0x308 bytes in the engine) as the pass bits and the cascade masks read it. Owner: port.
struct PassUnit {
    uint64_t view_param_fn = kUnitViewParamDefault;     // the vtable's +0x190
    uint64_t shape_count_fn = kUnitShapeCountDefault;   // the vtable's +0x1e8
    uint64_t shape_get_fn = kUnitShapeGetDefault;       // the vtable's +0x1f0
    uint64_t material_flag_fn = kUnitMaterialFlagDefault;   // the vtable's +0x230
    PassMaterialSet* material_set = nullptr;                // +0x38
    const float* sphere_override = nullptr;             // +0x60: null stands for the engine's pointer to +0x68 (the
                                                        //        normal case); else every shape's sphere is read
                                                        //        here, 16 bytes (meaning unknown)
    const UnitInfo* info = nullptr;                     // [[unit+0x78]+0x18]; a null [unit+0x78] faults (reads 0x8a)
    uint64_t setup_link = 0;                            // +0x80: f_80513080: the setup's address + 8, or 0 (meaning U)
    uint16_t shape_count = 0;                           // +0xf4 (model_shape_item_count)
    const ShapeRecord* shape_records = nullptr;         // +0x100 (0x70 bytes each)
    const ViewParamMaterial* materials = nullptr;            // +0x108 (0x80 bytes each; used when material_pointers is
                                                        //         null)
    const ViewParamMaterial* const* material_pointers = nullptr;   // +0x110
    PassShape* const* shapes = nullptr;                 // +0x158 (model_shape_item_get)
};

}  // namespace hr::port::model
