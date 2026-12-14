#pragma once

#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nvn/nvn_Object.h"

namespace nn::gfx {

enum ShaderStage : u32 {
    ShaderStage_Vertex = 0,
    ShaderStage_Hull = 1,
    ShaderStage_Domain = 2,
    ShaderStage_Geometry = 3,
    ShaderStage_Pixel = 4,
    ShaderStage_Compute = 5,
    ShaderStage_Stage8 = 6,
    ShaderStage_Task = 7,
    ShaderStage_Mesh = 8,
};

enum ShaderStageBit : u32 {
    ShaderStageBit_Vertex = 1u << ShaderStage_Vertex,
    ShaderStageBit_Hull = 1u << ShaderStage_Hull,
    ShaderStageBit_Domain = 1u << ShaderStage_Domain,
    ShaderStageBit_Geometry = 1u << ShaderStage_Geometry,
    ShaderStageBit_Pixel = 1u << ShaderStage_Pixel,
    ShaderStageBit_Compute = 1u << ShaderStage_Compute,
    ShaderStageBit_Stage8 = 1u << ShaderStage_Stage8,
    ShaderStageBit_Task = 1u << ShaderStage_Task,
    ShaderStageBit_Mesh = 1u << ShaderStage_Mesh,
    ShaderStageBit_AllGraphics = 0x1fu,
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
    ImageFormat_R8_G8_B8_A8_Snorm = MakeFormatValue(ChannelFormat_R8_G8_B8_A8, TypeFormat_Snorm),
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

enum LoadOp : u32 {
    LoadOp_Load = 0,
    LoadOp_Clear = 1,
    LoadOp_DontCare = 2,
};

enum StoreOp : u32 {
    StoreOp_Store = 0,
    StoreOp_DontCare = 1,
};

enum BarrierBit : u32 {
    BarrierBit_OrderPrimitives = 1u << 0,
    BarrierBit_OrderFragments = 1u << 1,
    BarrierBit_OrderFragmentsTiled = 1u << 2,
    BarrierBit_OrderIndirectData = 1u << 3,
    BarrierBit_InvalidateTexture = 1u << 4,
    BarrierBit_InvalidateShader = 1u << 5,
    BarrierBit_InvalidateTextureDescriptor = 1u << 6,
    BarrierBit_InvalidateZcull = 1u << 7,
    BarrierBit_InvalidateL2Cache = 1u << 8,
};

enum ClearColorMask : u32 {
    ClearColorMask_R = 1u << 0,
    ClearColorMask_G = 1u << 1,
    ClearColorMask_B = 1u << 2,
    ClearColorMask_A = 1u << 3,
    ClearColorMask_Rgba = 0xfu,
};

/// A box of texels: NVN's (zero unless given)
using CopyRegion = NvnCopyRegion;

struct BufferRange {
    u64 address = 0;
    u64 size = 0;
};
static_assert(sizeof(BufferRange) == 0x10);

struct RenderingAttachmentInfo {
    const NvnTextureObject* pTexture = nullptr;
    const NvnTextureViewObject* pView = nullptr;
    u32 format = 0;
    LoadOp loadOp = LoadOp_Load;
    StoreOp storeOp = StoreOp_Store;
    f32 clearColor[4] = {};
};

struct RenderingDepthAttachmentInfo {
    const NvnTextureObject* pTexture = nullptr;
    const NvnTextureViewObject* pView = nullptr;
    u32 format = 0;
    LoadOp depthLoadOp = LoadOp_Load;
    StoreOp depthStoreOp = StoreOp_Store;
    LoadOp stencilLoadOp = LoadOp_Load;
    StoreOp stencilStoreOp = StoreOp_Store;
    f32 clearDepth = 1.0f;
    u32 clearStencil = 0;
};

struct RenderingInfo {
    static constexpr s32 MaxColorAttachments = 8;
    s32 colorAttachmentCount = 0;
    RenderingAttachmentInfo colorAttachments[MaxColorAttachments] = {};
    RenderingDepthAttachmentInfo depthAttachment = {};
    s32 renderAreaX = 0;
    s32 renderAreaY = 0;
    s32 renderAreaWidth = 0;
    s32 renderAreaHeight = 0;
    u32 flags = 0;
};

struct SecondaryInheritanceInfo {
    u32 recordingMode = 0;
    s32 colorAttachmentCount = 0;
    u32 colorFormats[RenderingInfo::MaxColorAttachments] = {};
    u32 depthFormat = 0;
    u32 flags = 0;
};

struct TextureDesc {
    NvnTextureTarget target = NvnTextureTarget::Target2d;
    u32 width = 1;
    u32 height = 1;
    u32 depth = 1;
    u32 levels = 1;
    NvnFormat format = NvnFormat::None;
    u32 samples = 0;
    NvnTextureDepthStencilMode depthStencilMode = NvnTextureDepthStencilMode::Depth;
    NvnTextureFlags flags = NvnTextureFlags::None;
    s64 stride = 0;
    NvnTextureSwizzle swizzle[4] = {NvnTextureSwizzle::Zero, NvnTextureSwizzle::Zero, NvnTextureSwizzle::Zero,
                                    NvnTextureSwizzle::Zero};
    bool hasSwizzle = false;
};

struct SamplerDesc {
    u32 minFilter = 0;
    u32 magFilter = 0;
    u32 wrapS = 0;
    u32 wrapT = 0;
    u32 wrapR = 0;
    f32 minLod = 0.0f;
    f32 maxLod = 1000.0f;
    f32 lodBias = 0.0f;
    u32 compareMode = 0;
    u32 compareFunc = 0;
    f32 borderColor[4] = {};
    f32 maxAnisotropy = 1.0f;
    u32 reductionFilter = 0;
};

struct WindowDesc {
    void* pNativeWindow = nullptr;
    NvnTextureObject* const* ppTextures = nullptr;
    s32 numTextures = 0;
    s32 numActiveTextures = 0;
    s32 presentInterval = 0;
};

struct BlendTargetDesc {
    u8 srcColor = 0;
    u8 dstColor = 0;
    u8 srcAlpha = 0;
    u8 dstAlpha = 0;
    u8 colorEquation = 0;
    u8 alphaEquation = 0;
};

struct BlendDesc {
    static constexpr s32 MaxTargets = 8;
    u32 blendEnableMask = 0;
    u32 logicOp = 3;  // Copy
    BlendTargetDesc targets[MaxTargets] = {};
};

struct DepthStencilDesc {
    u8 depthTest = 0;
    u8 depthWrite = 0;
    u8 depthFunc = 0;
    u8 stencilTest = 0;
    u8 stencilFunc = 0;
    u8 stencilFail = 0;
    u8 stencilDepthFail = 0;
    u8 stencilDepthPass = 0;
};

struct PolygonDesc {
    u8 cullMode = 0;
    u8 frontFace = 1;  // Ccw
    u8 polygonMode = 2;  // Fill
    u32 offsetEnables = 0;
};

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

enum class Face : u32 {
    None = 0,
    Front = 1,
    Back = 2,
    FrontAndBack = 3,
};

enum class FrontFace : u32 {   // the gfx numbers (NVN's are the other way: f_812c3450)
    Ccw = 0,
    Cw = 1,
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

enum ChannelMask : u32 {
    ChannelMask_R = 1u << 0,
    ChannelMask_G = 1u << 1,
    ChannelMask_B = 1u << 2,
    ChannelMask_A = 1u << 3,
    ChannelMask_Rgba = 0xfu,
};

enum PolygonOffsetEnable : u32 {
    PolygonOffsetEnable_Point = 1u << 0,
    PolygonOffsetEnable_Line = 1u << 1,
    PolygonOffsetEnable_Fill = 1u << 2,
    PolygonOffsetEnable_All = PolygonOffsetEnable_Point | PolygonOffsetEnable_Line | PolygonOffsetEnable_Fill,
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

/// nn::gfx's query targets (BeginQuery, EndQuery)
enum class QueryTarget : u32 {
    Timestamp = 0,
    SamplesPassed = 1,
    InputVertices = 2,
    InputPrimitives = 3,
    VertexShaderInvocations = 4,
    GeometryShaderInvocations = 5,
    GeometryShaderPrimitives = 6,
    ClippingInputPrimitives = 7,
    ClippingOutputPrimitives = 8,
    PixelShaderInvocations = 9,
    HullShaderInvocations = 10,
    DomainShaderInvocations = 11,
    ComputeShaderInvocations = 12,
};

/// The NVN counter of a query target; compute invocations have none (f_812c3510)
inline constexpr bool ToNvnCounterType(QueryTarget target, CounterType* pOut) {
    constexpr CounterType kTable[12] = {
        CounterType::Timestamp, CounterType::SamplesPassed, CounterType::InputVertices, CounterType::InputPrimitives,
        CounterType::VertexShaderInvocations, CounterType::GeometryShaderInvocations,
        CounterType::GeometryShaderPrimitives, CounterType::ClipperInputPrimitives,
        CounterType::ClipperOutputPrimitives, CounterType::FragmentShaderInvocations,
        CounterType::TessControlShaderInvocations, CounterType::TessEvaluationShaderInvocations,
    };
    const u32 index = static_cast<u32>(target);
    if (index >= 12) return false;
    *pOut = kTable[index];
    return true;
}

enum class ConditionalRenderMode : u32 {
    RenderIfEqual = 0,
    RenderIfNotEqual = 1,
};

inline u32 ToNvnPrimitive(PrimitiveTopology topology) {
    static constexpr u32 kTable[10] = {0, 1, 3, 4, 5, 0xa, 0xb, 0xc, 0xd, 0xe};
    return kTable[static_cast<u32>(topology)];
}

inline u32 ToNvnIndexType(IndexFormat format) {
    static constexpr u32 kTable[3] = {0, 1, 2};
    return kTable[static_cast<u32>(format)];
}

inline constexpr u32 kNvnShaderStages[9] = {0, 3, 4, 2, 1, 5, 8, 6, 7};

constexpr u32 ToNvnShaderStage(ShaderStage stage) {
    return kNvnShaderStages[static_cast<u32>(stage)];
}

constexpr u32 ToNvnShaderStageBits(u32 stageBits) {
    u32 out = 0;
    for (u32 bit = 0; bit < 9; ++bit) {
        if ((stageBits & (1u << bit)) != 0) {
            out |= 1u << ToNvnShaderStage(static_cast<ShaderStage>(bit));
        }
    }
    return out;
}

/// Where the window's (0, 0) is (NVN's window origin mode)
enum class WindowOriginMode : u32 {
    LowerLeft = 0,
    UpperLeft = 1,
};

/// The clip space's depth range (NVN's depth mode)
enum class DepthMode : u32 {
    NearIsMinusW = 0,
    NearIsZero = 1,
};

/// What nvnDeviceGetInteger is asked (NVN's device info numbers, as renderer/api/nvn_api.h names them)
enum class DeviceInfo : u32 {
    ApiMajorVersion = 0x0,
    ApiMinorVersion = 0x1,
    UniformBufferAlignment = 0x4,
    CounterAlignment = 0xa,
    IndirectDrawAlignment = 0xd,
    TextureDescriptorSize = 0xf,
    SamplerDescriptorSize = 0x10,
    ReservedTextureDescriptors = 0x11,
    ReservedSamplerDescriptors = 0x12,
    CommandBufferControlAlignment = 0x14,
    ShaderScratchMemoryScaleFactorRecommended = 0x18,
    ShaderScratchMemoryAlignment = 0x19,
    ShaderScratchMemoryGranularity = 0x1a,
    SupportsAstcFormats = 0x2a,
    GlslcMaxSupportedGpuCodeMajorVersion = 0x2e,
    GlslcMinSupportedGpuCodeMajorVersion = 0x2f,
    GlslcMaxSupportedGpuCodeMinorVersion = 0x30,
    GlslcMinSupportedGpuCodeMinorVersion = 0x31,
    IndirectDispatchAlignment = 0x35,
    ZcullSaveRestoreAlignment = 0x36,
    LinearTextureStrideAlignment = 0x38,
    LinearRenderTargetStrideAlignment = 0x39,
    ShaderCodeMemoryPoolPaddingSize = 0x4e,
    QueueCommandMemoryMinSize = 0x51,      // agl's queue memory settings' command memory (gfx_queue_memory_defaults)
    QueueCommandMemoryDefaultSize = 0x52,  // sead's queue's command memory when its argument says -1
    QueueComputeMemoryDefaultSize = 0x55,  // its compute memory then, and the settings' compute memory
    QueueControlMemoryMinSize = 0x5b,      // the settings' control memory
    QueueControlMemoryDefaultSize = 0x5c,  // sead's queue's control memory when its argument says -1
    // (past renderer/api/nvn_api.h's list: named by what nn::gfx's buffer alignment asks them for)
    ConditionalRenderAlignment = 0x6f,
    TransformFeedbackAlignment = 0x71,
    TransformFeedbackControlAlignment = 0x72,
    TransformFeedbackStrideAlignment = 0x73,
    ShaderBufferAlignment = 0x7c,
};

/// An NVN device's flags (NVNdeviceFlagBits): its debug layer's levels 0 to 4 among them
enum class DeviceFlag : u32 {
    None = 0,
    DebugEnable = 1u << 0,                // (debug level 2)
    DebugSkipCallsOnError = 1u << 1,
    DebugDrawValidation = 1u << 2,        // (level 3)
    DeferredFinalize = 1u << 3,
    DebugDrawValidationHeavy = 1u << 4,   // (level 4)
    DebugEnableLevel0 = 1u << 5,
    DebugEnableLevel1 = 1u << 6,
};
NN_UTIL_ENUM_FLAGS(DeviceFlag)

/// A queue's builder flags (NVN's: renderer/api/nvn_api.h names the first two)
enum class QueueFlags : u32 {
    None = 0,
    NoFragmentInterlock = 1u << 0,
    NoZcull = 1u << 1,
    Flag2 = 1u << 2,   // (not in renderer/api/nvn_api.h: agl's queues made with a primary queue set it)
    Flag3 = 1u << 3,   // (not in renderer/api/nvn_api.h; sead's queue sets it)
    Flag4 = 1u << 4,   // (not in renderer/api/nvn_api.h)
};
NN_UTIL_ENUM_FLAGS(QueueFlags)

}  // namespace nn::gfx
