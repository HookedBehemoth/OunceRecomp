#pragma once

#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

// A draw's fixed state as plain values: what the engine's state classes hold (gfx_State.h, agl's vertex array) and what the
// renderer takes (libs/include/vk/gpu_cmd_api.h). They can be copied, compared and zeroed as any value. The enums' numbers are
// those the engine's draw contexts keep in their bytes and its tables give (gfx_StateInfo.cpp)

namespace nn::gfx {

enum class BlendFunc : u8 {
    Zero = 1,
    One = 2,
    SrcColor = 3,
    OneMinusSrcColor = 4,
    SrcAlpha = 5,
    OneMinusSrcAlpha = 6,
    DstAlpha = 7,
    OneMinusDstAlpha = 8,
    DstColor = 9,
    OneMinusDstColor = 10,
    SrcAlphaSaturate = 11,
    Src1Color = 0x10,
    OneMinusSrc1Color = 0x11,
    Src1Alpha = 0x12,
    OneMinusSrc1Alpha = 0x13,
    ConstantColor = 0x61,
    OneMinusConstantColor = 0x62,
    ConstantAlpha = 0x63,
    OneMinusConstantAlpha = 0x64,
};

enum class BlendEquation : u8 {
    Add = 1,
    Sub = 2,
    ReverseSub = 3,
    Min = 4,
    Max = 5,
};

/// The depth and the stencil test's
enum class CompareFunc : u8 {
    Never = 1,
    Less = 2,
    Equal = 3,
    Lequal = 4,
    Greater = 5,
    Notequal = 6,
    Gequal = 7,
    Always = 8,
};

enum class StencilOp : u8 {
    Keep = 1,
    Zero = 2,
    Replace = 3,
    Incr = 4,
    Decr = 5,
    Invert = 6,
    IncrWrap = 7,
    DecrWrap = 8,
};

/// The faces culled, and the faces a stencil value is for
enum class Face : u8 {
    None = 0,
    Front = 1,
    Back = 2,
    FrontAndBack = 3,
};

/// The winding of a front face
enum class FrontFace : u8 {
    Cw = 0,
    Ccw = 1,
};

enum class PolygonMode : u8 {
    Point = 0,
    Line = 1,
    Fill = 2,
};

/// The polygon modes that the depth bias is for
enum class PolygonOffset : u8 {
    None = 0,
    Point = 1u << 0,
    Line = 1u << 1,
    Fill = 1u << 2,
    All = Point | Line | Fill,
};
NN_UTIL_ENUM_FLAGS(PolygonOffset)

enum class LogicOp : u8 {
    Clear = 0,
    And = 1,
    AndReverse = 2,
    Copy = 3,
    AndInverted = 4,
    Noop = 5,
    Xor = 6,
    Or = 7,
    Nor = 8,
    Equiv = 9,
    Invert = 10,
    OrReverse = 11,
    CopyInverted = 12,
    OrInverted = 13,
    Nand = 14,
    Set = 15,
};

/// How a colour target blends
struct BlendTargetState {
    u8 target = 0;
    BlendFunc srcColor = BlendFunc::One;
    BlendFunc dstColor = BlendFunc::Zero;
    BlendFunc srcAlpha = BlendFunc::One;
    BlendFunc dstAlpha = BlendFunc::Zero;
    BlendEquation colorEquation = BlendEquation::Add;
    BlendEquation alphaEquation = BlendEquation::Add;
    u8 reserved07 = 0;
};
static_assert(sizeof(BlendTargetState) == 0x8);

/// Which targets blend, and the logic operation
struct ColorState {
    u8 blendTargets = 0;   // a bit a target
    LogicOp logicOp = LogicOp::Copy;
    u8 reserved02[2] = {};
};
static_assert(sizeof(ColorState) == 0x4);

/// The channels written, 4 bits a target: r, g, b, a
struct ChannelMaskState {
    static constexpr u32 AllChannels = 0xf;

    u32 channels = 0xffffffffu;
};
static_assert(sizeof(ChannelMaskState) == 0x4);

/// A face's stencil test
struct StencilFaceState {
    CompareFunc func : 4 = CompareFunc::Always;
    StencilOp fail : 4 = StencilOp::Keep;
    StencilOp depthFail : 4 = StencilOp::Keep;
    StencilOp depthPass : 4 = StencilOp::Keep;
};
static_assert(sizeof(StencilFaceState) == 0x2);

/// The depth and stencil tests (their masks and references are commands of their own)
struct DepthStencilTestState {
    bool depthTest = false;
    bool depthWrite = true;
    CompareFunc depthFunc = CompareFunc::Less;
    bool stencilTest = false;
    StencilFaceState front;
    StencilFaceState back;
};
static_assert(sizeof(DepthStencilTestState) == 0x8);

struct PolygonState {
    Face cullFace = Face::None;
    FrontFace frontFace = FrontFace::Ccw;
    PolygonMode mode = PolygonMode::Fill;
    PolygonOffset offset = PolygonOffset::None;
};
static_assert(sizeof(PolygonState) == 0x4);

struct MultisampleState {
    bool isEnabled = true;
    u8 samples = 0;   // 0: one
    bool alphaToCoverage = false;
    u8 reserved03 = 0;
};
static_assert(sizeof(MultisampleState) == 0x4);

/// Where a vertex attribute is read from; the default is one no buffer has
struct VertexAttribState {
    u8 format = 0;     // nvn::Format, 0: none
    u8 stream = 0;
    u16 offset = 0;    // in a vertex of its stream
};
static_assert(sizeof(VertexAttribState) == 0x4);

struct VertexStreamState {
    u32 stride = 0;
    u32 divisor = 0;   // the instances a value is for; 0: a value a vertex
};
static_assert(sizeof(VertexStreamState) == 0x8);

}  // namespace nn::gfx
