#pragma once

#include "nn/gfx/gfx_FixedState.h"
#include "nn/types.h"

// How a texture is sampled, as a plain value: what the engine's samplers hold and what the renderer's descriptors are
// registered with (libs/include/vk/gpu_object_api.h). The enums' numbers are those of the engine's tables and descriptions

namespace nn::gfx {

enum class MinFilter : u8 {
    Nearest = 0,
    Linear = 1,
    NearestMipmapNearest = 2,
    LinearMipmapNearest = 3,
    NearestMipmapLinear = 4,
    LinearMipmapLinear = 5,
};

enum class MagFilter : u8 {
    Nearest = 0,
    Linear = 1,
};

enum class WrapMode : u8 {
    Clamp = 0,
    Repeat = 1,
    MirrorClamp = 2,
    MirrorClampToEdge = 3,
    MirrorClampToBorder = 4,
    ClampToBorder = 5,
    MirroredRepeat = 6,
    ClampToEdge = 7,
};

/// What the texels a sample covers become
enum class SamplerReduction : u8 {
    Average = 0,
    Min = 1,
    Max = 2,
};

struct SamplerState {
    MinFilter minFilter = MinFilter::NearestMipmapLinear;
    MagFilter magFilter = MagFilter::Linear;
    WrapMode wrap[3] = {WrapMode::Repeat, WrapMode::Repeat, WrapMode::Repeat};   // s, t, r
    bool isComparing = false;   // (a shadow sampler: the reference against the texel)
    CompareFunc compareFunc = CompareFunc::Less;
    SamplerReduction reduction = SamplerReduction::Average;
    f32 minLod = -1000.0f;
    f32 maxLod = 1000.0f;
    f32 lodBias = 0.0f;
    f32 maxAnisotropy = 1.0f;
    f32 borderColor[4] = {};
};
static_assert(sizeof(SamplerState) == 0x28);

/// A sampler in the room that the engine's classes have for one
union alignas(8) SamplerStorage {
    u8 bytes[0x40] = {};
    SamplerState state;
};
static_assert(sizeof(SamplerStorage) == 0x40);

}  // namespace nn::gfx
