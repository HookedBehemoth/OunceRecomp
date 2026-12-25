#pragma once

#include "nn/types.h"

namespace agl {

/// An agl texture format (index into `tera::kTextureFormats` / `hr_pFormatInfos`).
enum class TextureFormat : u8 {
    Invalid = 0,
    R8_Unorm = 1,
    R8_Uint = 2,
    R8_Snorm = 3,
    R16_Unorm = 0x05,
    R16_Float = 0x09,
    R8_G8_Unorm = 0x0a,
    R8_G8_Snorm = 0x0c,
    R32_Float = 0x14,
    R16_G16_Unorm = 0x15,
    R16_G16_Snorm = 0x16,
    R16_G16_Float = 0x19,
    R11_G11_B10_Float = 0x1a,
    R9_G9_B9_E5_SharedExp = 0x1b,
    R8_G8_B8_A8_Unorm = 0x1e,
    R8_G8_B8_A8_UnormSrgb = 0x22,
    R10_G10_B10_A2_Unorm = 0x23,
    R32_G32_Float = 0x27,
    R16_G16_B16_A16_Unorm = 0x28,
    R16_G16_B16_A16_Float = 0x2c,
    R32_G32_B32_A32_Float = 0x2f,
    FirstCompressed = 0x30,
    BC1_Unorm = 0x30,
    BC1_UnormSrgb = 0x31,
    BC2_Unorm = 0x32,
    BC2_UnormSrgb = 0x33,
    BC3_Unorm = 0x34,
    BC3_UnormSrgb = 0x35,
    BC4_Unorm = 0x36,
    BC4_Snorm = 0x37,
    BC5_Unorm = 0x38,
    BC5_Snorm = 0x39,
    BC6_Ufloat = 0x3a,
    BC6_Sfloat = 0x3b,
    BC7_Unorm = 0x3c,
    BC7_UnormSrgb = 0x3d,
    EndCompressed = 0x5a,
    FirstDepth = 0x5a,
    D16_Unorm = 0x5a,
    D32_Float = 0x5c,
    D24_Unorm_S8_Uint = 0x5d,
    D32_Float_S8_Uint_X24 = 0x5e,
    EndDepth = 0x5f,
};

constexpr bool IsCompressed(TextureFormat format) {
    return format >= TextureFormat::FirstCompressed && format < TextureFormat::EndCompressed;
}

constexpr bool IsDepth(TextureFormat format) {
    return format >= TextureFormat::FirstDepth && format < TextureFormat::EndDepth;
}

constexpr bool IsStencil(TextureFormat format) {
    return format == TextureFormat::D24_Unorm_S8_Uint || format == TextureFormat::D32_Float_S8_Uint_X24;
}

/// Channel swizzle component in `TextureSamplerData::viewSwizzle`.
enum class TextureSwizzle : u8 {
    Zero = 0,
    One = 1,
    Red = 2,
    Green = 3,
    Blue = 4,
    Alpha = 5,
};

}  // namespace agl
