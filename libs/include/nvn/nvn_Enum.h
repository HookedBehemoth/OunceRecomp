#pragma once

#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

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

/// NVNtextureSwizzle: what a view reads into a channel
enum class TextureSwizzle : u32 {
    Zero = 0,
    One = 1,
    R = 2,
    G = 3,
    B = 4,
    A = 5,
};

/// NVNtextureDepthStencilMode: which part of a depth-stencil texture a view reads
enum class TextureDepthStencilMode : u32 {
    Depth = 0,
    Stencil = 1,
};

/// NVNminFilter
enum class MinFilter : u32 {
    Nearest = 0,
    Linear = 1,
    NearestMipmapNearest = 2,
    LinearMipmapNearest = 3,
    NearestMipmapLinear = 4,
    LinearMipmapLinear = 5,
};

/// NVNmagFilter
enum class MagFilter : u32 {
    Nearest = 0,
    Linear = 1,
};

/// NVNcompareMode
enum class CompareMode : u32 {
    None = 0,
    CompareRToTexture = 1,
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
enum class MemoryPoolFlags : u32 {
    None = 0,
    CpuNoAccess = 1u << 0,
    CpuUncached = 1u << 1,
    CpuCached = 1u << 2,
    GpuNoAccess = 1u << 3,
    GpuUncached = 1u << 4,
    GpuCached = 1u << 5,
    ShaderCode = 1u << 6,
    Compressible = 1u << 7,
    Physical = 1u << 8,
    Virtual = 1u << 9,
};
NN_UTIL_ENUM_FLAGS(MemoryPoolFlags)

/// NVNformat: a texture's, a view's or a vertex attribute's format
enum class Format : u32 {
    None = 0x0,
    R8 = 0x1,
    R8sn = 0x2,
    R8ui = 0x3,
    R8i = 0x4,
    R16f = 0x5,
    R16 = 0x6,
    R16sn = 0x7,
    R16ui = 0x8,
    R16i = 0x9,
    R32f = 0xa,
    R32ui = 0xb,
    R32i = 0xc,
    Rg8 = 0xd,
    Rg8sn = 0xe,
    Rg8ui = 0xf,
    Rg8i = 0x10,
    Rg16f = 0x11,
    Rg16 = 0x12,
    Rg16sn = 0x13,
    Rg16ui = 0x14,
    Rg16i = 0x15,
    Rg32f = 0x16,
    Rg32ui = 0x17,
    Rg32i = 0x18,
    Rgb8 = 0x19,
    Rgb8sn = 0x1a,
    Rgb8ui = 0x1b,
    Rgb8i = 0x1c,
    Rgb16f = 0x1d,
    Rgb16 = 0x1e,
    Rgb16sn = 0x1f,
    Rgb16ui = 0x20,
    Rgb16i = 0x21,
    Rgb32f = 0x22,
    Rgb32ui = 0x23,
    Rgb32i = 0x24,
    Rgba8 = 0x25,
    Rgba8sn = 0x26,
    Rgba8ui = 0x27,
    Rgba8i = 0x28,
    Rgba16f = 0x29,
    Rgba16 = 0x2a,
    Rgba16sn = 0x2b,
    Rgba16ui = 0x2c,
    Rgba16i = 0x2d,
    Rgba32f = 0x2e,
    Rgba32ui = 0x2f,
    Rgba32i = 0x30,
    Stencil8 = 0x31,
    Depth16 = 0x32,
    Depth24 = 0x33,
    Depth32f = 0x34,
    Depth24Stencil8 = 0x35,
    Depth32fStencil8 = 0x36,
    Rgbx8Srgb = 0x37,
    Rgba8Srgb = 0x38,
    Rgba4 = 0x39,
    Rgb5 = 0x3a,
    Rgb5a1 = 0x3b,
    Rgb565 = 0x3c,
    Rgb10a2 = 0x3d,
    Rgb10a2ui = 0x3e,
    R11g11b10f = 0x3f,
    Rgb9e5f = 0x40,
    RgbDxt1 = 0x41,
    RgbaDxt1 = 0x42,
    RgbaDxt3 = 0x43,
    RgbaDxt5 = 0x44,
    RgbDxt1Srgb = 0x45,
    RgbaDxt1Srgb = 0x46,
    RgbaDxt3Srgb = 0x47,
    RgbaDxt5Srgb = 0x48,
    Rgtc1Unorm = 0x49,
    Rgtc1Snorm = 0x4a,
    Rgtc2Unorm = 0x4b,
    Rgtc2Snorm = 0x4c,
    BptcUnorm = 0x4d,
    BptcUnormSrgb = 0x4e,
    BptcSfloat = 0x4f,
    BptcUfloat = 0x50,
    R8Ui2f = 0x51,
    R8I2f = 0x52,
    R16Ui2f = 0x53,
    R16I2f = 0x54,
    R32Ui2f = 0x55,
    R32I2f = 0x56,
    Rg8Ui2f = 0x57,
    Rg8I2f = 0x58,
    Rg16Ui2f = 0x59,
    Rg16I2f = 0x5a,
    Rg32Ui2f = 0x5b,
    Rg32I2f = 0x5c,
    Rgb8Ui2f = 0x5d,
    Rgb8I2f = 0x5e,
    Rgb16Ui2f = 0x5f,
    Rgb16I2f = 0x60,
    Rgb32Ui2f = 0x61,
    Rgb32I2f = 0x62,
    Rgba8Ui2f = 0x63,
    Rgba8I2f = 0x64,
    Rgba16Ui2f = 0x65,
    Rgba16I2f = 0x66,
    Rgba32Ui2f = 0x67,
    Rgba32I2f = 0x68,
    Rgb10a2sn = 0x69,
    Rgb10a2i = 0x6a,
    Rgb10a2Ui2f = 0x6b,
    Rgb10a2I2f = 0x6c,
    Rgbx8 = 0x6d,
    Rgbx8sn = 0x6e,
    Rgbx8ui = 0x6f,
    Rgbx8i = 0x70,
    Rgbx16f = 0x71,
    Rgbx16 = 0x72,
    Rgbx16sn = 0x73,
    Rgbx16ui = 0x74,
    Rgbx16i = 0x75,
    Rgbx32f = 0x76,
    Rgbx32ui = 0x77,
    Rgbx32i = 0x78,
    RgbaAstc4x4 = 0x79,
    RgbaAstc5x4 = 0x7a,
    RgbaAstc5x5 = 0x7b,
    RgbaAstc6x5 = 0x7c,
    RgbaAstc6x6 = 0x7d,
    RgbaAstc8x5 = 0x7e,
    RgbaAstc8x6 = 0x7f,
    RgbaAstc8x8 = 0x80,
    RgbaAstc10x5 = 0x81,
    RgbaAstc10x6 = 0x82,
    RgbaAstc10x8 = 0x83,
    RgbaAstc10x10 = 0x84,
    RgbaAstc12x10 = 0x85,
    RgbaAstc12x12 = 0x86,
    RgbaAstc4x4Srgb = 0x87,
    RgbaAstc5x4Srgb = 0x88,
    RgbaAstc5x5Srgb = 0x89,
    RgbaAstc6x5Srgb = 0x8a,
    RgbaAstc6x6Srgb = 0x8b,
    RgbaAstc8x5Srgb = 0x8c,
    RgbaAstc8x6Srgb = 0x8d,
    RgbaAstc8x8Srgb = 0x8e,
    RgbaAstc10x5Srgb = 0x8f,
    RgbaAstc10x6Srgb = 0x90,
    RgbaAstc10x8Srgb = 0x91,
    RgbaAstc10x10Srgb = 0x92,
    RgbaAstc12x10Srgb = 0x93,
    RgbaAstc12x12Srgb = 0x94,
    Bgr565 = 0x95,
    Bgr5 = 0x96,
    Bgr5a1 = 0x97,
    A1bgr5 = 0x98,
    Bgrx8 = 0x99,
    Bgra8 = 0x9a,
    Bgrx8Srgb = 0x9b,
    Bgra8Srgb = 0x9c,
};

/// NVNtextureFlags: how a texture is laid out and used
enum class TextureFlags : u32 {
    None = 0,
    Display = 0x1,
    VideoDecode = 0x2,
    Image = 0x4,
    Compressible = 0x8,
    Linear = 0x10,
    Sparse = 0x20,
    LinearRenderTarget = 0x40,
    AdaptiveZcull = 0x80,
    Depth16PreferFastClear = 0x100,
    MinimalLayout = 0x200,
    ZcullSupportStencil = 0x400,
    DisableBothCompression = 0x1000,
};
NN_UTIL_ENUM_FLAGS(TextureFlags)

/// NVNcopyFlags: the texture copies' filter, engine and mirroring
enum class CopyFlags : u32 {
    None = 0,
    LinearFilter = 1u << 0,
    Engine2d = 1u << 1,
    MirrorX = 1u << 2,
    MirrorY = 1u << 3,
    MirrorZ = 1u << 4,
};
NN_UTIL_ENUM_FLAGS(CopyFlags)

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
