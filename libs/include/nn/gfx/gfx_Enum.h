#pragma once

#include "nn/types.h"

namespace nn::gfx {

enum ShaderStage : u32 {
    ShaderStage_Vertex = 0,
    ShaderStage_Hull = 1,
    ShaderStage_Domain = 2,
    ShaderStage_Geometry = 3,
    ShaderStage_Pixel = 4,
    ShaderStage_Compute = 5,
};

enum ShaderStageBit : u32 {
    ShaderStageBit_Vertex = 1u << ShaderStage_Vertex,
    ShaderStageBit_Hull = 1u << ShaderStage_Hull,
    ShaderStageBit_Domain = 1u << ShaderStage_Domain,
    ShaderStageBit_Geometry = 1u << ShaderStage_Geometry,
    ShaderStageBit_Pixel = 1u << ShaderStage_Pixel,
    ShaderStageBit_Compute = 1u << ShaderStage_Compute,
};

enum PrimitiveTopology : u32 {
    PrimitiveTopology_PointList = 0,
    PrimitiveTopology_LineList = 1,
    PrimitiveTopology_LineStrip = 2,
    PrimitiveTopology_TriangleList = 3,
    PrimitiveTopology_TriangleStrip = 4,
    PrimitiveTopology_LineListAdjacency = 5,
    PrimitiveTopology_LineStripAdjacency = 6,
    PrimitiveTopology_TriangleListAdjacency = 7,
    PrimitiveTopology_TriangleStripAdjacency = 8,
    PrimitiveTopology_PatchList = 9,
};

enum IndexFormat : u32 {
    IndexFormat_Uint8 = 0,
    IndexFormat_Uint16 = 1,
    IndexFormat_Uint32 = 2,
};

/// The channel layout of an image or attribute format (the high byte of ImageFormat / AttributeFormat).
enum ChannelFormat : u32 {
    ChannelFormat_Undefined = 0,
    ChannelFormat_R4_G4 = 1,
    ChannelFormat_R8 = 2,
    ChannelFormat_R4_G4_B4_A4 = 3,
    ChannelFormat_A4_B4_G4_R4 = 4,
    ChannelFormat_R5_G5_B5_A1 = 5,
    ChannelFormat_A1_B5_G5_R5 = 6,
    ChannelFormat_R5_G6_B5 = 7,
    ChannelFormat_B5_G6_R5 = 8,
    ChannelFormat_R8_G8 = 9,
    ChannelFormat_R16 = 10,
    ChannelFormat_R8_G8_B8_A8 = 11,
    ChannelFormat_B8_G8_R8_A8 = 12,
    ChannelFormat_R9_G9_B9_E5 = 13,
    ChannelFormat_R10_G10_B10_A2 = 14,
    ChannelFormat_R11_G11_B10 = 15,
    ChannelFormat_B10_G11_R11 = 16,
    ChannelFormat_R10_G11_B11 = 17,
    ChannelFormat_R16_G16 = 18,
    ChannelFormat_R24_G8 = 19,
    ChannelFormat_R32 = 20,
    ChannelFormat_R16_G16_B16_A16 = 21,
    ChannelFormat_R32_G8_X24 = 22,
    ChannelFormat_R32_G32 = 23,
    ChannelFormat_R32_G32_B32 = 24,
    ChannelFormat_R32_G32_B32_A32 = 25,
    ChannelFormat_Bc1 = 26,
    ChannelFormat_Bc2 = 27,
    ChannelFormat_Bc3 = 28,
    ChannelFormat_Bc4 = 29,
    ChannelFormat_Bc5 = 30,
    ChannelFormat_Bc6 = 31,
    ChannelFormat_Bc7 = 32,
};

/// How the channels of an image or attribute format are read (the low byte of ImageFormat / AttributeFormat).
enum TypeFormat : u32 {
    TypeFormat_Undefined = 0,
    TypeFormat_Unorm = 1,
    TypeFormat_Snorm = 2,
    TypeFormat_Uint = 3,
    TypeFormat_Sint = 4,
    TypeFormat_Float = 5,
    TypeFormat_UnormSrgb = 6,
    TypeFormat_DepthStencil = 7,
    TypeFormat_UintToFloat = 8,
    TypeFormat_SintToFloat = 9,
    TypeFormat_Ufloat = 10,
};

constexpr u32 MakeFormatValue(ChannelFormat channel, TypeFormat type) {
    return (static_cast<u32>(channel) << 8) | static_cast<u32>(type);
}

constexpr ChannelFormat GetChannelFormat(u32 format) { return static_cast<ChannelFormat>(format >> 8); }
constexpr TypeFormat GetTypeFormat(u32 format) { return static_cast<TypeFormat>(format & 0xffu); }

/// A vertex attribute format: ChannelFormat << 8 | TypeFormat.
enum AttributeFormat : u32 {
    AttributeFormat_Undefined = 0,
    AttributeFormat_4_4_Unorm = MakeFormatValue(ChannelFormat_R4_G4, TypeFormat_Unorm),
    AttributeFormat_8_Unorm = MakeFormatValue(ChannelFormat_R8, TypeFormat_Unorm),
    AttributeFormat_8_Snorm = MakeFormatValue(ChannelFormat_R8, TypeFormat_Snorm),
    AttributeFormat_8_Uint = MakeFormatValue(ChannelFormat_R8, TypeFormat_Uint),
    AttributeFormat_8_Sint = MakeFormatValue(ChannelFormat_R8, TypeFormat_Sint),
    AttributeFormat_8_UintToFloat = MakeFormatValue(ChannelFormat_R8, TypeFormat_UintToFloat),
    AttributeFormat_8_SintToFloat = MakeFormatValue(ChannelFormat_R8, TypeFormat_SintToFloat),
    AttributeFormat_8_8_Unorm = MakeFormatValue(ChannelFormat_R8_G8, TypeFormat_Unorm),
    AttributeFormat_8_8_Snorm = MakeFormatValue(ChannelFormat_R8_G8, TypeFormat_Snorm),
    AttributeFormat_8_8_Uint = MakeFormatValue(ChannelFormat_R8_G8, TypeFormat_Uint),
    AttributeFormat_8_8_Sint = MakeFormatValue(ChannelFormat_R8_G8, TypeFormat_Sint),
    AttributeFormat_8_8_UintToFloat = MakeFormatValue(ChannelFormat_R8_G8, TypeFormat_UintToFloat),
    AttributeFormat_8_8_SintToFloat = MakeFormatValue(ChannelFormat_R8_G8, TypeFormat_SintToFloat),
    AttributeFormat_16_Unorm = MakeFormatValue(ChannelFormat_R16, TypeFormat_Unorm),
    AttributeFormat_16_Snorm = MakeFormatValue(ChannelFormat_R16, TypeFormat_Snorm),
    AttributeFormat_16_Uint = MakeFormatValue(ChannelFormat_R16, TypeFormat_Uint),
    AttributeFormat_16_Sint = MakeFormatValue(ChannelFormat_R16, TypeFormat_Sint),
    AttributeFormat_16_Float = MakeFormatValue(ChannelFormat_R16, TypeFormat_Float),
    AttributeFormat_16_UintToFloat = MakeFormatValue(ChannelFormat_R16, TypeFormat_UintToFloat),
    AttributeFormat_16_SintToFloat = MakeFormatValue(ChannelFormat_R16, TypeFormat_SintToFloat),
    AttributeFormat_8_8_8_8_Unorm = MakeFormatValue(ChannelFormat_R8_G8_B8_A8, TypeFormat_Unorm),
    AttributeFormat_8_8_8_8_Snorm = MakeFormatValue(ChannelFormat_R8_G8_B8_A8, TypeFormat_Snorm),
    AttributeFormat_8_8_8_8_Uint = MakeFormatValue(ChannelFormat_R8_G8_B8_A8, TypeFormat_Uint),
    AttributeFormat_8_8_8_8_Sint = MakeFormatValue(ChannelFormat_R8_G8_B8_A8, TypeFormat_Sint),
    AttributeFormat_8_8_8_8_UintToFloat = MakeFormatValue(ChannelFormat_R8_G8_B8_A8, TypeFormat_UintToFloat),
    AttributeFormat_8_8_8_8_SintToFloat = MakeFormatValue(ChannelFormat_R8_G8_B8_A8, TypeFormat_SintToFloat),
    AttributeFormat_10_10_10_2_Unorm = MakeFormatValue(ChannelFormat_R10_G10_B10_A2, TypeFormat_Unorm),
    AttributeFormat_10_10_10_2_Snorm = MakeFormatValue(ChannelFormat_R10_G10_B10_A2, TypeFormat_Snorm),
    AttributeFormat_10_10_10_2_Uint = MakeFormatValue(ChannelFormat_R10_G10_B10_A2, TypeFormat_Uint),
    AttributeFormat_10_10_10_2_Sint = MakeFormatValue(ChannelFormat_R10_G10_B10_A2, TypeFormat_Sint),
    AttributeFormat_16_16_Unorm = MakeFormatValue(ChannelFormat_R16_G16, TypeFormat_Unorm),
    AttributeFormat_16_16_Snorm = MakeFormatValue(ChannelFormat_R16_G16, TypeFormat_Snorm),
    AttributeFormat_16_16_Uint = MakeFormatValue(ChannelFormat_R16_G16, TypeFormat_Uint),
    AttributeFormat_16_16_Sint = MakeFormatValue(ChannelFormat_R16_G16, TypeFormat_Sint),
    AttributeFormat_16_16_Float = MakeFormatValue(ChannelFormat_R16_G16, TypeFormat_Float),
    AttributeFormat_16_16_UintToFloat = MakeFormatValue(ChannelFormat_R16_G16, TypeFormat_UintToFloat),
    AttributeFormat_16_16_SintToFloat = MakeFormatValue(ChannelFormat_R16_G16, TypeFormat_SintToFloat),
    AttributeFormat_32_Uint = MakeFormatValue(ChannelFormat_R32, TypeFormat_Uint),
    AttributeFormat_32_Sint = MakeFormatValue(ChannelFormat_R32, TypeFormat_Sint),
    AttributeFormat_32_Float = MakeFormatValue(ChannelFormat_R32, TypeFormat_Float),
    AttributeFormat_16_16_16_16_Unorm = MakeFormatValue(ChannelFormat_R16_G16_B16_A16, TypeFormat_Unorm),
    AttributeFormat_16_16_16_16_Snorm = MakeFormatValue(ChannelFormat_R16_G16_B16_A16, TypeFormat_Snorm),
    AttributeFormat_16_16_16_16_Uint = MakeFormatValue(ChannelFormat_R16_G16_B16_A16, TypeFormat_Uint),
    AttributeFormat_16_16_16_16_Sint = MakeFormatValue(ChannelFormat_R16_G16_B16_A16, TypeFormat_Sint),
    AttributeFormat_16_16_16_16_Float = MakeFormatValue(ChannelFormat_R16_G16_B16_A16, TypeFormat_Float),
    AttributeFormat_16_16_16_16_UintToFloat = MakeFormatValue(ChannelFormat_R16_G16_B16_A16, TypeFormat_UintToFloat),
    AttributeFormat_16_16_16_16_SintToFloat = MakeFormatValue(ChannelFormat_R16_G16_B16_A16, TypeFormat_SintToFloat),
    AttributeFormat_32_32_Uint = MakeFormatValue(ChannelFormat_R32_G32, TypeFormat_Uint),
    AttributeFormat_32_32_Sint = MakeFormatValue(ChannelFormat_R32_G32, TypeFormat_Sint),
    AttributeFormat_32_32_Float = MakeFormatValue(ChannelFormat_R32_G32, TypeFormat_Float),
    AttributeFormat_32_32_32_Uint = MakeFormatValue(ChannelFormat_R32_G32_B32, TypeFormat_Uint),
    AttributeFormat_32_32_32_Sint = MakeFormatValue(ChannelFormat_R32_G32_B32, TypeFormat_Sint),
    AttributeFormat_32_32_32_Float = MakeFormatValue(ChannelFormat_R32_G32_B32, TypeFormat_Float),
    AttributeFormat_32_32_32_32_Uint = MakeFormatValue(ChannelFormat_R32_G32_B32_A32, TypeFormat_Uint),
    AttributeFormat_32_32_32_32_Sint = MakeFormatValue(ChannelFormat_R32_G32_B32_A32, TypeFormat_Sint),
    AttributeFormat_32_32_32_32_Float = MakeFormatValue(ChannelFormat_R32_G32_B32_A32, TypeFormat_Float),
};

/// An image (texture or color target) format: ChannelFormat << 8 | TypeFormat. The common ones; any other is
/// MakeFormatValue of its parts.
enum ImageFormat : u32 {
    ImageFormat_Undefined = 0,
    ImageFormat_R8_Unorm = MakeFormatValue(ChannelFormat_R8, TypeFormat_Unorm),
    ImageFormat_R8_G8_Unorm = MakeFormatValue(ChannelFormat_R8_G8, TypeFormat_Unorm),
    ImageFormat_R16_Unorm = MakeFormatValue(ChannelFormat_R16, TypeFormat_Unorm),
    ImageFormat_R16_Float = MakeFormatValue(ChannelFormat_R16, TypeFormat_Float),
    ImageFormat_R8_G8_B8_A8_Unorm = MakeFormatValue(ChannelFormat_R8_G8_B8_A8, TypeFormat_Unorm),
    ImageFormat_R8_G8_B8_A8_UnormSrgb = MakeFormatValue(ChannelFormat_R8_G8_B8_A8, TypeFormat_UnormSrgb),
    ImageFormat_B8_G8_R8_A8_Unorm = MakeFormatValue(ChannelFormat_B8_G8_R8_A8, TypeFormat_Unorm),
    ImageFormat_R10_G10_B10_A2_Unorm = MakeFormatValue(ChannelFormat_R10_G10_B10_A2, TypeFormat_Unorm),
    ImageFormat_R11_G11_B10_Float = MakeFormatValue(ChannelFormat_R11_G11_B10, TypeFormat_Float),
    ImageFormat_R16_G16_Float = MakeFormatValue(ChannelFormat_R16_G16, TypeFormat_Float),
    ImageFormat_R32_Float = MakeFormatValue(ChannelFormat_R32, TypeFormat_Float),
    ImageFormat_R16_G16_B16_A16_Float = MakeFormatValue(ChannelFormat_R16_G16_B16_A16, TypeFormat_Float),
    ImageFormat_R32_G32_Float = MakeFormatValue(ChannelFormat_R32_G32, TypeFormat_Float),
    ImageFormat_R32_G32_B32_A32_Float = MakeFormatValue(ChannelFormat_R32_G32_B32_A32, TypeFormat_Float),
    ImageFormat_D16_Unorm = MakeFormatValue(ChannelFormat_R16, TypeFormat_DepthStencil),
    ImageFormat_D24_Unorm_S8_Uint = MakeFormatValue(ChannelFormat_R24_G8, TypeFormat_DepthStencil),
    ImageFormat_D32_Float = MakeFormatValue(ChannelFormat_R32, TypeFormat_DepthStencil),
    ImageFormat_D32_Float_S8_Uint_X24 = MakeFormatValue(ChannelFormat_R32_G8_X24, TypeFormat_DepthStencil),
};

/// The dimension of a texture or texture view.
enum ImageDimension : u32 {
    ImageDimension_1d = 0,
    ImageDimension_2d = 1,
    ImageDimension_3d = 2,
    ImageDimension_CubeMap = 3,
    ImageDimension_1dArray = 4,
    ImageDimension_2dArray = 5,
    ImageDimension_2dMultisample = 6,
    ImageDimension_2dMultisampleArray = 7,
    ImageDimension_CubeMapArray = 8,
};

/// The memory pool properties (MemoryPoolInfo::SetMemoryPoolProperty): CPU and GPU access bits.
enum MemoryPoolProperty : u32 {
    MemoryPoolProperty_CpuInvisible = 1u << 0,
    MemoryPoolProperty_CpuUncached = 1u << 1,
    MemoryPoolProperty_CpuCached = 1u << 2,
    MemoryPoolProperty_GpuInvisible = 1u << 3,
    MemoryPoolProperty_GpuUncached = 1u << 4,
    MemoryPoolProperty_GpuCached = 1u << 5,
    MemoryPoolProperty_ShaderCode = 1u << 6,
    MemoryPoolProperty_Compressible = 1u << 7,
};

inline u32 ToNvnPrimitive(PrimitiveTopology topology) {
    static constexpr u32 kTable[10] = {0, 1, 3, 4, 5, 0xa, 0xb, 0xc, 0xd, 0xe};
    return kTable[static_cast<u32>(topology)];
}

inline u32 ToNvnIndexType(IndexFormat format) {
    static constexpr u32 kTable[3] = {0, 1, 2};
    return kTable[static_cast<u32>(format)];
}

inline u32 ToNvnShaderStage(ShaderStage stage) {
    static constexpr u32 kTable[9] = {0, 3, 4, 2, 1, 5, 8, 6, 7};
    return kTable[static_cast<u32>(stage)];
}

inline u32 ToNvnShaderStageBits(u32 stageBits) {
    u32 out = 0;
    for (u32 bit = 0; bit < 9; ++bit) {
        if ((stageBits & (1u << bit)) != 0) {
            out |= 1u << ToNvnShaderStage(static_cast<ShaderStage>(bit));
        }
    }
    return out;
}

}  // namespace nn::gfx
