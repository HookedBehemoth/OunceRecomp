#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_State.h"
#include "nn/types.h"

namespace nn::gfx {

class BlendState;
class DepthStencilState;
class Device;
class RasterizerState;
class Shader;
class VertexState;

/// What the states are made from. The values are nn::gfx's own numbers.
enum class CompareFunction : u8 { Never, Less, Equal, LessEqual, Greater, NotEqual, GreaterEqual, Always };
enum class CullMode : u8 { None, Front, Back };
enum class BlendFactor : u8 {
    Zero = 0,
    One = 1,
    SourceColor = 2,
    OneMinusSourceColor = 3,
    DestinationColor = 4,
    OneMinusDestinationColor = 5,
    SourceAlpha = 6,
    OneMinusSourceAlpha = 7,
};
enum class BlendFunction : u8 { Add, Subtract, ReverseSubtract, Min, Max };

struct StencilFaceInfo {
    u8 failOperation = 0;
    u8 depthFailOperation = 0;
    u8 passOperation = 0;
    u8 compareFunction = 7;
    u8 reference = 0;
    u8 reserved05[3] = {};
};

struct DepthStencilStateInfo {
    static constexpr u16 Flag_DepthTest = 1u << 0;
    static constexpr u16 Flag_DepthWrite = 1u << 1;

    CompareFunction compareFunction = CompareFunction::Less;
    u8 stencilReadMask = 0xff;
    u8 stencilWriteMask = 0xff;
    u8 reserved03 = 0;
    u16 flags = 0;
    u8 reserved06[2] = {};
    StencilFaceInfo front{};
    u8 reserved10[8] = {};
    StencilFaceInfo back{};
};
static_assert(NN_OFFSETOF(DepthStencilStateInfo, back) == 0x18);
static_assert(sizeof(DepthStencilStateInfo) == 0x20);

struct BlendTargetStateInfo {
    static constexpr u8 Flag_Blend = 1u << 0;
    static constexpr u8 AllChannels = 0xf;

    u8 flags = 0;
    BlendFactor sourceColor = BlendFactor::One;
    BlendFactor destinationColor = BlendFactor::Zero;
    BlendFunction colorFunction = BlendFunction::Add;
    BlendFactor sourceAlpha = BlendFactor::One;
    BlendFactor destinationAlpha = BlendFactor::Zero;
    BlendFunction alphaFunction = BlendFunction::Add;
    u8 channelMask = AllChannels;
    u8 reserved08[0x18] = {};
};
static_assert(sizeof(BlendTargetStateInfo) == 0x20);

struct BlendStateInfo {
    u8 targetCount = 0;
    u8 logicOperation = 5;
    u16 flags = 0;
    f32 constant[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    u32 reserved14 = 0;
    const BlendTargetStateInfo* pTargets = nullptr;

    u64 CalcMemorySize() const { return targetCount * 8; }   // of a blend state
};
static_assert(NN_OFFSETOF(BlendStateInfo, pTargets) == 0x18);

struct RasterizerStateInfo {
    static constexpr u16 Flag_Scissor = 1u << 3;

    u8 fillMode = 2;
    u8 frontFace = 0;
    CullMode cullMode = CullMode::Back;
    u8 primitiveType = 3;
    u16 flags = 0;
    u8 conservativeMode = 0;
    u8 reserved07 = 0;
    f32 slopeScaledDepthBias = 0.0f;
    s32 depthBias = 0;
    f32 depthBiasClamp = 0.0f;
    u32 reserved14 = 0;
    u8 sampleCount = 1;
    u8 reserved19 = 0;
    u16 multisampleFlags = 0;
    u32 sampleMask = 0xffffffffu;
};
static_assert(NN_OFFSETOF(RasterizerStateInfo, sampleMask) == 0x1c);

struct SamplerInfo {
    u8 addressU = 0;
    u8 addressV = 0;
    u8 addressW = 0;
    u8 compareFunction = 0;
    u8 borderColor = 0;
    u8 maxAnisotropy = 0;
    u16 filterMode = 0;
    f32 minLod = 0.0f;
    f32 maxLod = 0.0f;
    f32 lodBias = 0.0f;
    u8 reserved14[0xc] = {};   // (SetDefault leaves it)

    void SetDefault();   // f_812bd1d0
};
static_assert(sizeof(SamplerInfo) == 0x20);

struct VertexAttributeStateInfo {
    u8 reserved00 = 0;
    u8 reserved01 = 0;
    s16 location = 0;
    u16 bufferIndex = 0;
    u16 reserved06 = 0;
    s32 offset = 0;
    s32 format = 0;
    const char* pName = nullptr;   // finds the location in a shader
    u64 reserved18[2] = {};

    /// f_80020200 (location -1)
    void SetDefault() {
        reserved00 = 0;
        offset = 0;
        format = 0;
        pName = nullptr;
        location = -1;
        bufferIndex = 0;
    }
};
static_assert(sizeof(VertexAttributeStateInfo) == 0x28);

struct VertexBufferStateInfo {
    s32 stride = 0;
    s32 divisor = 0;
    u64 reserved08 = 0;

    /// f_800201f0
    void SetDefault() {
        stride = 0;
        divisor = 0;
    }
};
static_assert(sizeof(VertexBufferStateInfo) == 0x10);

struct VertexStateInfo {
    // A location that the shader names has at most this number
    static constexpr s32 MaxLocation = 15;

    u16 attributeCount = 0;
    u16 bufferCount = 0;
    u32 reserved04 = 0;
    const VertexAttributeStateInfo* pAttributes = nullptr;
    const VertexBufferStateInfo* pBuffers = nullptr;

    u64 CalcMemorySize() const;   // f_80441ee0: of a vertex state
};
static_assert(sizeof(VertexStateInfo) == 0x18);

/// An attribute format as an nvn::Format; -1: it has none (f_812c3380)
s32 FindVertexFormat(s32 format);

/// The vertex state (nn::gfx::InitializeState): the streams' strides and divisors, the attributes at their locations (a
/// named one where the shader has it, when there is a shader), the unplaced locations below the last given the defaults; the
/// others' are gfx_State.h's
GUEST_REPLACE() void InitializeState(VertexState* pState, const Device* pDevice,
                                                          const VertexStateInfo& info, const Shader* pShader);

}  // namespace nn::gfx
