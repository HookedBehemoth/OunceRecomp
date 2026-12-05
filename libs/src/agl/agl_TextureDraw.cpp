#include "agl/agl_TextureDraw.h"

#include <algorithm>
#include <cmath>

#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "sead/sead_Projection.h"

namespace agl::record {

namespace {

constexpr u32 kConstant_Matrix = 0;
constexpr u32 kConstant_Size = 1;

template <typename T>
const T& GetObject(const void* pSlot) { return **static_cast<const T* const*>(pSlot); }

/// The unit rectangle's way to the viewport
void CalcMatrix(f32 out[4][4], const TextureDraw& draw, f32 width, f32 height) {
    const ViewportBounds& bounds = draw.pViewport->bounds;
    const f32 halfWidth = (bounds.x1 - bounds.x0) * 0.5f;
    const f32 halfHeight = (bounds.y1 - bounds.y0) * 0.5f;
    sead::OrthoProjection projection(0.0f, 1.0f, halfHeight, -halfHeight, -halfWidth, halfWidth);
    const s32 depthMode = *static_cast<const s32*>(engine::GetAddresses().pGraphicsDepthMode);
    const nn::util::MatrixRowMajor4x4f& view = projection.GetProjectionMatrix(depthMode);

    const f32 scaleX = draw.pScale[0] * width;
    const f32 scaleY = draw.pScale[1] * height;
    const f32 x = std::fma(scaleX, 0.5f, draw.pPosition[0] - ((bounds.x0 + bounds.x1) * 0.5f - bounds.x0));
    const f32 y = -std::fma(scaleY, 0.5f, draw.pPosition[1] - ((bounds.y0 + bounds.y1) * 0.5f - bounds.y0));
    const f32 columnX[4] = {scaleX, 0.0f, 0.0f, x};
    const f32 columnY[4] = {0.0f, scaleY, 0.0f, y};
    const f32 last[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    for (s32 row = 0; row < 4; row++) {
        const f32* p = view.m[row];
        for (s32 i = 0; i < 4; i++) {
            const f32 sum = std::fma(0.0f, p[2], std::fma(columnY[i], p[1], columnX[i] * p[0]));
            out[row][i] = last[i] * p[3] + sum;
        }
    }
}

/// agl's own programs
struct Programs {
    u8 unk00[0x10] = {};
    const ShaderProgram* const* ppPrograms = nullptr;   // +0x10
};

}  // namespace

void SetConstant(DrawHolder& holder, const ShaderProgram& program, u32 index, const void* pData, u64 size) {
    ResolveProgram(program.state.lock, program);
    const u32 offset = program.GetConstantOffset(index);
    if (offset == LocationWord::kNone) return;
    const auto& constants = GetObject<SystemConstants>(engine::GetAddresses().pSystemConstants);
    nn::gfx::CommandBuffer(holder.pCommands).UpdateUniformBuffer(constants.address, constants.size,
                                                                    static_cast<s32>(offset), size, pData);
}

void DrawTexture(DrawHolder& holder, const ShaderProgram& program, const TextureDraw& draw) {
    const DynamicTextureShape& shape = draw.pSampler->shape;
    const u32 level = draw.level == TextureDraw::Level_First ? 0u : static_cast<u32>(draw.level);
    constexpr u16 kType_1dArray = 3;
    const u32 leastHeight = shape.type == kType_1dArray ? shape.height : 1u;
    const f32 width = static_cast<f32>(std::max(static_cast<u32>(shape.width) >> level, 1u));
    const f32 height = static_cast<f32>(std::max(static_cast<u32>(shape.height) >> level, leastHeight));

    const f32 size[4] = {width, height, 1.0f / width, 1.0f / height};
    SetConstant(holder, program, kConstant_Size, size, sizeof size);
    BindTexture(holder, program, 0, reinterpret_cast<TextureSampler&>(*draw.pSampler));
    f32 matrix[4][4];
    CalcMatrix(matrix, draw, width, height);
    SetConstant(holder, program, kConstant_Matrix, matrix, sizeof matrix);

    // (the members' names are guesses: this mesh is the unit rectangle)
    const auto& arrays = GetObject<PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays);
    const auto& meshes = GetObject<PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
    const auto& indices = reinterpret_cast<const IndexStream&>(meshes.sphere);
    BindVertexStates(holder, arrays.sphere);
    BindVertexBuffers(holder, arrays.sphere);
    DrawIndices(holder, indices, indices.primitive, 1);
}

void CopyTexture(DrawHolder& holder, const TextureDraw& draw) {
    constexpr u32 kProgram = 9;
    const ShaderProgramVariations& variations =
        *GetObject<Programs>(engine::GetAddresses().pScaledDrawPrograms).ppPrograms[kProgram]->pVariations;
    const u32 variation = draw.isOtherVariation == 1 ? variations.pOptions[0].stride : 0u;
    const ShaderProgram& program = *variations.GetVariation(variation);
    BindProgram(holder, program);
    DrawTexture(holder, program, draw);
}

void DrawReducedTexture(DrawHolder& holder, const TextureDraw& draw, u32 reduction, f32 value) {
    constexpr u32 kFirstProgram = 9;
    constexpr u32 kMaxReduction = 4;
    constexpr u32 kConstant_Value = 12;
    const bool hasProgram = reduction >= 1 && reduction <= kMaxReduction;
    const u32 index = kFirstProgram + (hasProgram ? reduction : 0u);
    const ShaderProgram& program = *GetObject<Programs>(engine::GetAddresses().pScaledDrawPrograms).ppPrograms[index];
    BindProgram(holder, program);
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
    const ShaderProgram& program = *GetObject<Programs>(engine::GetAddresses().pScaledDrawPrograms).pList->pPlain->pVariations->pDefault;
    BindProgram(holder, program);
    DrawTexture(holder, program, draw);
}

void DrawGammaTexture(DrawHolder& holder, const TextureDraw& draw, f32 gamma) {
    struct Programs {
        struct List {
            u8 unk000[0x1f8] = {};
            const ShaderProgram* pGamma = nullptr;   // +0x1f8
        };
        u8 unk00[0x10] = {};
        const List* pList = nullptr;   // +0x10
    };
    constexpr u32 kConstant_Gamma = 0x1a;
    const ShaderProgram& program = *GetObject<Programs>(engine::GetAddresses().pAglPrograms).pList->pGamma->pVariations->pDefault;
    BindProgram(holder, program);
    SetConstant(holder, program, kConstant_Gamma, &gamma, sizeof gamma);
    DrawTexture(holder, program, draw);
}

}  // namespace agl::record
