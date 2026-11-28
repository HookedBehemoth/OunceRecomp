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
