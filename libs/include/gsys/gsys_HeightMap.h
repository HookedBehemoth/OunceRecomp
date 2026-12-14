#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

// ---- The stage's height map parameters --------------------------------------------------------------------------------

extern const agl::utl::ParameterTypeId HeightMapParamTypeId;

/// An array parameter: its parent's items come first, then its own
struct ParamArray {
    /// Its own items (the vtable's +0x78, +0x80)
    virtual const void* GetItem(s32 index) const { return nullptr; }
    virtual s32 GetCount() const { return count; }

    /// The items with the parents' (scene_param_int_sum)
    s32 GetTotalCount() const;
    /// The item of an index over the parents' items and its own (f_80722c50)
    const void* FindItem(s32 index) const;

    u8 reserved08[8] = {};
    const ParamArray* pParent = nullptr;    // +0x10
    const void* pItems = nullptr;           // +0x18
    u8 reserved20[4] = {};
    s32 count = 0;                          // +0x24
};
static_assert(NN_OFFSETOF(ParamArray, pParent) == 0x10);
static_assert(NN_OFFSETOF(ParamArray, pItems) == 0x18);
static_assert(NN_OFFSETOF(ParamArray, count) == 0x24);

/// A layer of the height map: the heights it holds, and the height above which it is used
struct HeightMapLayer {
    f32 bottom = 0.0f;    // +0x0
    f32 top = 0.0f;       // +0x4
    f32 above = 0.0f;     // +0x8
};

/// The stage's height map parameters (GameBancParam::pHeightMapParam)
struct HeightMapParam : agl::utl::InheritedParameterObj<HeightMapParam> {
    u8 reserved28[0x10] = {};
    const char* pName = nullptr;       // +0x38: empty: no height map
    ParamArray layers;                 // +0x40: HeightMapLayer
    nn::util::Float3 max{};            // +0x68: the height map's box
    nn::util::Float3 min{};            // +0x74
    f32 sizePerTexel = 0.0f;                  // +0x80
    u8 ownMin = 0;                     // +0x84
    u8 ownMax = 0;                     // +0x85
    u8 ownLayers = 0;                  // +0x86
    u8 ownSizePerTexel = 0;                   // +0x87
    u8 ownName = 0;                    // +0x88

};
static_assert(NN_OFFSETOF(HeightMapParam, pName) == 0x38);
static_assert(NN_OFFSETOF(HeightMapParam, layers) == 0x40);
static_assert(NN_OFFSETOF(HeightMapParam, max) == 0x68);
static_assert(NN_OFFSETOF(HeightMapParam, min) == 0x74);
static_assert(NN_OFFSETOF(HeightMapParam, ownMin) == 0x84);
static_assert(NN_OFFSETOF(HeightMapParam, ownLayers) == 0x86);
static_assert(NN_OFFSETOF(HeightMapParam, ownName) == 0x88);
/// HeightMapParam's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&HeightMapParamTypeId,
                                 agl::utl::Inherit<&HeightMapParam::min, &HeightMapParam::ownMin>,   // f_8048f330
                                 agl::utl::Inherit<&HeightMapParam::max, &HeightMapParam::ownMax>,   // f_8048f390
                                 agl::utl::Inherit<&HeightMapParam::layers, &HeightMapParam::ownLayers>,   // f_811fc010
                                 agl::utl::Inherit<&HeightMapParam::sizePerTexel, &HeightMapParam::ownSizePerTexel>,   // f_8048ea00
                                 // scene_env_param_string_38:
                                 agl::utl::Inherit<&HeightMapParam::pName, &HeightMapParam::ownName>>
InheritedValues(const HeightMapParam*) { return {}; }

/// [g_84c9e878]: the object whose flag takes the layer above the array's
struct WaterObject878 {
    static constexpr u32 Flag_Unk9 = 1u << 9;

    u8 reserved000[0x120] = {};
    u32 flags = 0;   // +0x120
};

__attribute__((weak)) extern const WaterObject878* const s_pWaterObject878;

/// The layer argument's flag: bit 0 is whether the layer above the array's is taken (else the game's flags say)
constexpr u32 HeightMapLayer_Given = 1u << 8;

/// scene_env_height_map_params: the height map's words at height y. param0 is the box's corner (x, z), the layer's bottom
/// and unk80; param1 the inverse sizes, the layer's height and four times its index. Returns the layer, -1: no height map.
s32 CalcHeightMapWords(f32 y, nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param, u32 layer);
/// scene_env_height_map_params_b: the array's layer only
s32 CalcHeightMapWords(f32 y, nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param);

/// f_8048f840: the last layer when the game's flags say so, else the one before the first used below height y
s32 CalcHeightMapLayerWords(f32 y, nn::util::Float4& param0, nn::util::Float4& param1, const HeightMapParam& param);

/// The water's scale in a stage: fixed in some of them, else the given one
f32 CalcStageScale(const GameBancParam& stage, f32 scale);

}  // namespace gsys
