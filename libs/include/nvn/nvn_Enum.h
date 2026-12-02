#pragma once

#include "nn/types.h"

// The NVN state values the engine passes to the nvn* procs and keeps in its state objects (the C API's NVN_* enums,
// named as in NVN's C++ headers). The values are NVN's.

namespace nvn {

enum class BlendFunc : u32 {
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

enum class BlendEquation : u32 {
    Add = 1,
    Sub = 2,
    ReverseSub = 3,
    Min = 4,
    Max = 5,
};

/// The depth test and the alpha test (NVNdepthFunc / NVNalphaFunc share the values).
enum class DepthFunc : u32 {
    Never = 1,
    Less = 2,
    Equal = 3,
    Lequal = 4,
    Greater = 5,
    Notequal = 6,
    Gequal = 7,
    Always = 8,
};

enum class StencilFunc : u32 {
    Never = 1,
    Less = 2,
    Equal = 3,
    Lequal = 4,
    Greater = 5,
    Notequal = 6,
    Gequal = 7,
    Always = 8,
};

enum class StencilOp : u32 {
    Keep = 1,
    Zero = 2,
    Replace = 3,
    Incr = 4,
    Decr = 5,
    Invert = 6,
    IncrWrap = 7,
    DecrWrap = 8,
};

/// The faces culled (PolygonState::SetCullFace) and the faces a stencil setting applies to.
enum class Face : u32 {
    None = 0,
    Front = 1,
    Back = 2,
    FrontAndBack = 3,
};

enum class FrontFace : u32 {
    Cw = 0,
    Ccw = 1,
};

enum class PolygonMode : u32 {
    Point = 0,
    Line = 1,
    Fill = 2,
};

enum class LogicOp : u32 {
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

/// ChannelMaskState bits per color target.
enum ChannelMask : u32 {
    ChannelMask_R = 1u << 0,
    ChannelMask_G = 1u << 1,
    ChannelMask_B = 1u << 2,
    ChannelMask_A = 1u << 3,
    ChannelMask_Rgba = 0xfu,
};

/// nvnCommandBufferBarrier bits.
enum BarrierBits : u32 {
    BarrierBits_OrderPrimitives = 1u << 0,
    BarrierBits_OrderFragments = 1u << 1,
    BarrierBits_OrderFragmentsTiled = 1u << 2,
    BarrierBits_OrderIndirectData = 1u << 3,
    BarrierBits_InvalidateTexture = 1u << 4,
    BarrierBits_InvalidateShader = 1u << 5,
    BarrierBits_InvalidateTextureDescriptor = 1u << 6,
    BarrierBits_InvalidateZcull = 1u << 7,
    BarrierBits_InvalidateL2Cache = 1u << 8,
};

/// nvnCommandBufferClearColor / ClearDepthStencil and the copy calls' masks.
enum ClearColorMask : u32 {
    ClearColorMask_R = 1u << 0,
    ClearColorMask_G = 1u << 1,
    ClearColorMask_B = 1u << 2,
    ClearColorMask_A = 1u << 3,
    ClearColorMask_Rgba = 0xfu,
};

enum class TextureTarget : u32 {
    Target1d = 0,
    Target2d = 1,
    Target3d = 2,
    Target1dArray = 3,
    Target2dArray = 4,
    Target2dMultisample = 5,
    Target2dMultisampleArray = 6,
    TargetRectangle = 7,
    TargetCubemap = 8,
    TargetCubemapArray = 9,
    TargetBuffer = 10,
};

enum class ShaderStage : u32 {
    Vertex = 0,
    Fragment = 1,
    Geometry = 2,
    TessControl = 3,
    TessEvaluation = 4,
    Compute = 5,
    Task = 6,  // this NVN's task and mesh stages (agl's stage numbers 6 and 7; nn::gfx maps its stages 7, 8 to them)
    Mesh = 7,
    Stage8 = 8,  // a further stage agl binds blocks to (nn::gfx's stage 6)
};

enum ShaderStageBits : u32 {
    ShaderStageBits_Vertex = 1u << 0,
    ShaderStageBits_Fragment = 1u << 1,
    ShaderStageBits_Geometry = 1u << 2,
    ShaderStageBits_TessControl = 1u << 3,
    ShaderStageBits_TessEvaluation = 1u << 4,
    ShaderStageBits_Compute = 1u << 5,
    ShaderStageBits_AllGraphicsBits = 0x1fu,
};

enum class DrawPrimitive : u32 {
    Points = 0,
    Lines = 1,
    LineLoop = 2,
    LineStrip = 3,
    Triangles = 4,
    TriangleStrip = 5,
    TriangleFan = 6,
    Quads = 7,
    QuadStrip = 8,
    Polygon = 9,
    LinesAdjacency = 10,
    LineStripAdjacency = 11,
    TrianglesAdjacency = 12,
    TriangleStripAdjacency = 13,
    Patches = 14,
};

enum class IndexType : u32 {
    UnsignedByte = 0,
    UnsignedShort = 1,
    UnsignedInt = 2,
};

/// nvnMemoryPoolGetFlags / the flags a pool is made with.
enum MemoryPoolFlags : u32 {
    MemoryPoolFlags_CpuNoAccess = 1u << 0,
    MemoryPoolFlags_CpuUncached = 1u << 1,
    MemoryPoolFlags_CpuCached = 1u << 2,
    MemoryPoolFlags_GpuNoAccess = 1u << 3,
    MemoryPoolFlags_GpuUncached = 1u << 4,
    MemoryPoolFlags_GpuCached = 1u << 5,
    MemoryPoolFlags_ShaderCode = 1u << 6,
    MemoryPoolFlags_Compressible = 1u << 7,
    MemoryPoolFlags_Physical = 1u << 8,
    MemoryPoolFlags_Virtual = 1u << 9,
};

enum class CounterType : u32 {
    Timestamp = 0,
    SamplesPassed = 1,
    InputVertices = 2,
    InputPrimitives = 3,
    VertexShaderInvocations = 4,
    TessControlShaderInvocations = 5,
    TessEvaluationShaderInvocations = 6,
    GeometryShaderInvocations = 7,
    FragmentShaderInvocations = 8,
    TessEvaluationShaderPrimitives = 9,
    GeometryShaderPrimitives = 10,
    ClipperInputPrimitives = 11,
    ClipperOutputPrimitives = 12,
    PrimitivesGenerated = 13,
    TransformFeedbackPrimitivesWritten = 14,
    ZcullStats = 15,
    TimestampTop = 16,
};

enum class ConditionalRenderMode : u32 {
    RenderIfEqual = 0,
    RenderIfNotEqual = 1,
};

}  // namespace nvn
