#pragma once

#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"

// What a command's arguments choose from, as the renderer takes them (libs/include/vk/vk_Commands.h). The numbers are those the
// engine's tables and its files hold

namespace nn::gfx {

/// A program's stage, of the slots and constants bound to it. (nn::gfx's own ShaderStage counts them in another order:
/// ToProgramStage)
enum class ProgramStage : u32 {
    Vertex = 0,
    Fragment = 1,
    Geometry = 2,
    TessControl = 3,
    TessEvaluation = 4,
    Compute = 5,
    Task = 6,
    Mesh = 7,
    Stage8 = 8,   // a further stage that agl binds blocks to (nn::gfx's stage 6)
};

enum class ProgramStageBit : u32 {
    None = 0,
    Vertex = 1u << 0,
    Fragment = 1u << 1,
    Geometry = 1u << 2,
    TessControl = 1u << 3,
    TessEvaluation = 1u << 4,
    Compute = 1u << 5,
    Task = 1u << 6,
    Mesh = 1u << 7,
    Stage8 = 1u << 8,
    All = 0xff,   // (agl binds a program for these where it draws)
};
NN_UTIL_ENUM_FLAGS(ProgramStageBit)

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

/// Which of the stencil's values a command sets
enum class StencilValue : u32 {
    ValueMask,
    Mask,
    Ref,
};

/// What a slot of a texture or an image is bound to: the numbers of the texture and its sampler in one (GetTextureHandle,
/// GetImageHandle), as the engine's constant blocks hold it
enum class DescriptorHandle : u64 {};

}  // namespace nn::gfx
