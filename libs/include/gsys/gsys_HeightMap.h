#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/util/util_MathTypes.h"
#include "settings/HeightMapParam.h"

namespace gsys {

// ---- The stage's height map parameters --------------------------------------------------------------------------------

/// A layer of the height map: the heights it holds, and the height above which it is used
struct HeightMapLayer {
    f32 bottom = 0.0f;
    f32 top = 0.0f;
    f32 above = 0.0f;

    /// A layer as HeightMapParam's list has it
    static HeightMapLayer Of(const nn::util::Float3& value) { return {value.x, value.y, value.z}; }
};

using game::gfx::HeightMapParam;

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
