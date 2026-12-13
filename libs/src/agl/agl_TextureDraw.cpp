#include "agl/agl_TextureDraw.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "sead/sead_Projection.h"

namespace agl::record {

namespace {

constexpr u32 kConstant_Matrix = 0;
constexpr u32 kConstant_Size = 1;

/// The unit rectangle's way to the viewport
void CalcMatrix(f32 out[4][4], const TextureDraw& draw, f32 width, f32 height) {
    const ViewportBounds& bounds = draw.pViewport->bounds;
    const f32 halfWidth = (bounds.x1 - bounds.x0) * 0.5f;
    const f32 halfHeight = (bounds.y1 - bounds.y0) * 0.5f;
    sead::OrthoProjection projection(0.0f, 1.0f, halfHeight, -halfHeight, -halfWidth, halfWidth);
    const nn::util::MatrixRowMajor4x4f& view = projection.GetProjectionMatrix(agl::GetGraphicsDepthMode());

    const f32 scaleX = draw.pScale[0] * width;
    const f32 scaleY = draw.pScale[1] * height;
    const f32 x = nn::util::math::fma(scaleX, 0.5f, draw.pPosition[0] - ((bounds.x0 + bounds.x1) * 0.5f - bounds.x0));
    const f32 y = -nn::util::math::fma(scaleY, 0.5f, draw.pPosition[1] - ((bounds.y0 + bounds.y1) * 0.5f - bounds.y0));
    const f32 columnX[4] = {scaleX, 0.0f, 0.0f, x};
    const f32 columnY[4] = {0.0f, scaleY, 0.0f, y};
    const f32 last[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    for (s32 row = 0; row < 4; row++) {
        const f32* p = view.m[row];
        for (s32 i = 0; i < 4; i++) {
            const f32 sum = nn::util::math::fma(0.0f, p[2], nn::util::math::fma(columnY[i], p[1], columnX[i] * p[0]));
            out[row][i] = last[i] * p[3] + sum;
        }
    }
}

/// agl's own programs
struct Programs {
    u8 unk00[0x10] = {};
    const ShaderProgram* const* ppPrograms = nullptr;   // +0x10
};

/// One of agl's own programs by its index
const ShaderProgram& GetScaledDrawProgram(u32 index) {
    return *static_cast<Programs*>(hr_pScaledDrawPrograms)->ppPrograms[index];
}

/// The system's constants at an offset
void UpdateConstants(DrawHolder& holder, u32 offset, u64 size, const void* pData) {
    const auto& constants = *static_cast<SystemConstants*>(hr_pSystemConstants);
    nn::gfx::CommandBuffer(holder.pCommands).UpdateUniformBuffer(constants.address, constants.size,
                                                                    static_cast<s32>(offset), size, pData);
}

}  // namespace

void SetConstant(DrawHolder& holder, const ShaderProgram& program, u32 index, const void* pData, u64 size) {
    SetConstantVec(holder, program, index, pData, size);
}

bool SetConstantVec(DrawHolder& holder, const ShaderProgram& program, u32 index, const void* pData, u64 size) {
    ResolveProgram(program.state.lock, program);
    const u32 offset = program.GetConstantOffset(index);
    if (offset == LocationWord::kNone) return false;
    UpdateConstants(holder, offset, size, pData);
    return true;
}

bool SetConstantVec4(const ShaderProgram& program, DrawHolder& holder, u32 index, const f32* pValues) {
    return SetConstantVec(holder, program, index, pValues, 4 * sizeof(f32));
}

bool SetConstantVec4Copy(const ShaderProgram& program, DrawHolder& holder, u32 index, const f32* pValues) {
    return SetConstantVec(holder, program, index, pValues, 4 * sizeof(f32));
}

bool SetConstantVec2(const ShaderProgram& program, DrawHolder& holder, u32 index, const f32* pValues) {
    return SetConstantVec(holder, program, index, pValues, 2 * sizeof(f32));
}

bool SetConstantMatrix34(const ShaderProgram& program, DrawHolder& holder, u32 index, const f32* pValues) {
    return SetConstantVec(holder, program, index, pValues, 3 * 4 * sizeof(f32));
}

bool SetConstantMatrix44(const ShaderProgram& program, DrawHolder& holder, u32 index, const f32* pValues) {
    return SetConstantVec(holder, program, index, pValues, 4 * 4 * sizeof(f32));
}

bool SetConstantFloat(const ShaderProgram& program, DrawHolder& holder, u32 index, f32 value) {
    return SetConstantVec(holder, program, index, &value, sizeof value);
}

bool SetConstantWord(const ShaderProgram& program, DrawHolder& holder, u32 index, u32 value) {
    return SetConstantVec(holder, program, index, &value, sizeof value);
}

void SetConstantWords(const u32& offset, DrawHolder& holder, u32 wordCount, const void* pData) {
    UpdateConstants(holder, offset, static_cast<u64>(wordCount) * sizeof(u32), pData);
}

void SetWholeTexture(DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler) {
    constexpr u16 kType_1dArray = 3;
    const DynamicTextureShape& shape = sampler.shape;
    const u32 least = shape.type == kType_1dArray ? shape.height : 1u;
    const auto width = static_cast<f32>(nn::util::Max<u32>(shape.width, 1));
    const auto height = static_cast<f32>(nn::util::Max<u32>(shape.height, least));
    const f32 size[4] = {width, height, 1.0f / width, 1.0f / height};
    SetConstant(holder, program, kConstant_Size, size, sizeof size);
    BindTexture(program, holder, 0, sampler);
}

void DrawWholeTexture(DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler) {
    SetWholeTexture(holder, program, sampler);
    const VertexArray& quad = GetShapeVertexArrays().screenQuad;
    BindVertexStates(quad, holder);
    BindVertexBuffers(quad, holder);
    const IndexStream& mesh = GetShapeMeshes().screenQuad;
    DrawIndices(mesh, holder, mesh.primitive, 1);
}

void DrawTextureWithValues(DrawHolder& holder, TextureSamplerData* pSampler, const Viewport* pViewport, const void* pConstant5,
                           const void* pConstant7, const f32* pScale, const f32* pPosition, f32 value) {
    constexpr u32 kProgram = 50;
    constexpr u32 kConstant_5 = 5;
    constexpr u32 kConstant_Value = 6;
    constexpr u32 kConstant_7 = 7;
    constexpr u64 kPairSize = 2 * sizeof(f32);
    const ShaderProgram& program = GetScaledDrawProgram(kProgram);
    BindProgram(program, holder);
    SetConstant(holder, program, kConstant_5, pConstant5, kPairSize);
    SetConstant(holder, program, kConstant_Value, &value, sizeof value);
    SetConstant(holder, program, kConstant_7, pConstant7, kPairSize);
    TextureDraw draw;
    draw.pSampler = pSampler;
    draw.pViewport = pViewport;
    draw.pScale = pScale;
    draw.pPosition = pPosition;
    DrawTexture(holder, program, draw);
}

void DrawTexture(DrawHolder& holder, const ShaderProgram& program, const TextureDraw& draw) {
    const DynamicTextureShape& shape = draw.pSampler->shape;
    const u32 level = draw.level == TextureDraw::Level_First ? 0u : static_cast<u32>(draw.level);
    constexpr u16 kType_1dArray = 3;
    const u32 leastHeight = shape.type == kType_1dArray ? shape.height : 1u;
    const f32 width = static_cast<f32>(nn::util::Max(static_cast<u32>(shape.width) >> level, 1u));
    const f32 height = static_cast<f32>(nn::util::Max(static_cast<u32>(shape.height) >> level, leastHeight));

    const f32 size[4] = {width, height, 1.0f / width, 1.0f / height};
    SetConstant(holder, program, kConstant_Size, size, sizeof size);
    BindTexture(program, holder, 0, *draw.pSampler);
    f32 matrix[4][4];
    CalcMatrix(matrix, draw, width, height);
    SetConstant(holder, program, kConstant_Matrix, matrix, sizeof matrix);

    // (the members' names are guesses: this mesh is the unit rectangle)
    const auto& arrays = *static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays);
    const auto& meshes = *static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes);
    const auto& indices = meshes.sphere;
    BindVertexStates(arrays.sphere, holder);
    BindVertexBuffers(arrays.sphere, holder);
    DrawIndices(indices, holder, indices.primitive, 1);
}

void CopyTexture(DrawHolder& holder, const TextureDraw& draw) {
    constexpr u32 kProgram = 9;
    const ShaderProgramVariations& variations =
        *static_cast<Programs*>(hr_pScaledDrawPrograms)->ppPrograms[kProgram]->pVariations;
    const u32 variation = draw.isOtherVariation == 1 ? variations.pOptions[0].stride : 0u;
    const ShaderProgram& program = *variations.GetVariation(variation);
    BindProgram(program, holder);
    DrawTexture(holder, program, draw);
}

void DrawReducedTexture(DrawHolder& holder, const TextureDraw& draw, u32 reduction, f32 value) {
    constexpr u32 kFirstProgram = 9;
    constexpr u32 kMaxReduction = 4;
    constexpr u32 kConstant_Value = 12;
    const bool hasProgram = reduction >= 1 && reduction <= kMaxReduction;
    const u32 index = kFirstProgram + (hasProgram ? reduction : 0u);
    const ShaderProgram& program = GetScaledDrawProgram(index);
    BindProgram(program, holder);
    SetConstant(holder, program, kConstant_Value, &value, sizeof value);

    const f32 reduced = 1.0f / static_cast<f32>(1 << (reduction & 0x1f));
    const f32 scale[2] = {reduced, reduced};
    TextureDraw scaled = draw;
    scaled.pScale = scale;
    DrawTexture(holder, program, scaled);
}

void DrawPlainTexture(DrawHolder& holder, const TextureDraw& draw) {
    struct Programs {
        struct List {
            u8 unk00[0x48] = {};
            const ShaderProgram* pPlain = nullptr;   // +0x48
        };
        u8 unk00[0x10] = {};
        const List* pList = nullptr;   // +0x10
    };
    const ShaderProgram& program = *static_cast<Programs*>(hr_pScaledDrawPrograms)->pList->pPlain->pVariations->pDefault;
    BindProgram(program, holder);
    DrawTexture(holder, program, draw);
}

void DrawGammaTexture(DrawHolder& holder, const TextureDraw& draw, f32 gamma) {
    constexpr u32 kConstant_Gamma = 0x1a;
    const ShaderProgram& program = *GetSystemProgram(SystemShaderProgram::TextureGamma).pVariations->pDefault;
    BindProgram(program, holder);
    SetConstant(holder, program, kConstant_Gamma, &gamma, sizeof gamma);
    DrawTexture(holder, program, draw);
}

void DrawBlur(DrawHolder& holder, const TextureDraw& draw, u32 kernel, bool isX) {
    constexpr u32 kOption1 = 1;
    constexpr u32 kOptionX = 2;
    constexpr u32 kKernelShift = 2;
    const u32 variation = kOption1 | (isX ? kOptionX : 0u) | (kernel << kKernelShift);
    const ShaderProgram& program = *GetSystemProgram(SystemShaderProgram::ImageFilterGaussian).pVariations->GetVariation(variation);
    BindProgram(program, holder);
    DrawTexture(holder, program, draw);
}

void FillColor(DrawHolder& holder, const DynamicTextureShape& shape, const f32 (&color)[4]) {
    constexpr u32 kConstant_Color = 9;
    constexpr u16 kType_1dArray = 3;
    const ShaderProgram& program = GetSystemProgram(SystemShaderProgram::Luminance).pVariations->pPrograms[0];
    BindProgram(program, holder);
    SetConstant(holder, program, kConstant_Color, color, sizeof color);
    const u32 least = shape.type == kType_1dArray ? shape.height : 1u;
    const auto width = static_cast<f32>(nn::util::Max<u32>(shape.width, 1));
    const auto height = static_cast<f32>(nn::util::Max<u32>(shape.height, least));
    const f32 size[4] = {width, height, 1.0f / width, 1.0f / height};
    SetConstant(holder, program, kConstant_Size, size, sizeof size);

    const auto& arrays = *static_cast<PrimitiveShapeVertexArrays*>(hr_pPrimitiveVertexArrays);
    const auto& meshes = *static_cast<PrimitiveShapeMeshes*>(hr_pPrimitiveMeshes);
    const auto& indices = meshes.sphere;
    BindVertexStates(arrays.sphere, holder);
    BindVertexBuffers(arrays.sphere, holder);
    DrawIndices(indices, holder, indices.primitive, 1);
}

}  // namespace agl::record
