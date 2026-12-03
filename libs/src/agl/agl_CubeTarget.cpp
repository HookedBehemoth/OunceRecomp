#include <algorithm>
#include <cmath>

#include "agl/agl_CubeMap.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

// Drawing into the faces of a cube texture, and the copy of the newest captured cube into the one the scene samples

namespace agl::env {

namespace {

constexpr u32 kFaceCount = 6;
constexpr u8 kFormat_Depth = 0x5c;

s32 GetViewportMode() { return *static_cast<const s32*>(engine::GetAddresses().pViewportMode); }

u32 GetSizeAt(const DynamicTextureShape& shape, u32 level) { return std::max<u32>(shape.width >> (level & 31u), 1); }

void WaitForTexture(DrawHolder& holder, const RegisteredTextureData& texture) {
    record::Barrier(holder, reinterpret_cast<const record::BarrierTarget&>(texture), {nvn::BarrierBits_OrderFragments});
}

void SetWholeViewport(DrawHolder& holder, const RenderBuffer& buffer) {
    Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + kVirtualTableHeader;
    viewport.bounds = CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(), GetViewportMode());
    record::SetViewport(holder, viewport, buffer);
}

/// The texture over the whole target (f_8084ef80)
void DrawWhole(DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler) {
    constexpr u32 kConstant_Matrix = 0;
    constexpr u32 kConstant_Color = 9;
    constexpr u32 kConstant_IsSwizzled = 11;
    constexpr u8 kSwizzledBit = 1u << 0;
    // (from the unit rectangle to the screen)
    static constexpr f32 kMatrix[4][4] = {{2.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    static constexpr f32 kWhite[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    record::BindTexture(holder, program, 0, reinterpret_cast<TextureSampler&>(sampler));
    record::SetConstant(holder, program, kConstant_Matrix, kMatrix, sizeof kMatrix);
    record::SetConstant(holder, program, kConstant_Color, kWhite, sizeof kWhite);
    const s32 isSwizzled = (sampler.flags & kSwizzledBit) != 0 ? 1 : 0;
    record::SetConstant(holder, program, kConstant_IsSwizzled, &isSwizzled, sizeof isSwizzled);
    // (the members' names are guesses: this mesh is the unit rectangle)
    const auto& indices = reinterpret_cast<const IndexStream&>(record::GetShapeMeshes().sphere);
    record::BindVertexStates(holder, record::GetShapeVertexArrays().sphere);
    record::BindVertexBuffers(holder, record::GetShapeVertexArrays().sphere);
    record::DrawIndices(holder, indices, indices.primitive, 1);
}

}  // namespace

bool CubeTarget::BeginDrawing(DrawHolder& holder, bool isDoubleSize, bool hasDepth) {
    zcullMemory.offset = 0;
    zcullMemory.pPool = nullptr;
    zcullMemory.pBlock = nullptr;
    DynamicTextureDesc desc;
    desc.width = desc.height = GetSizeAt(cube.shape, 0);
    if (isDoubleSize) {
        desc.width = desc.height = desc.width * 2;
        flags |= Flag_DoubleSize;
        desc.format = cube.format;
        record::FreeTexture(pFaceBuffer);
        pFaceBuffer = &record::AllocateTexture(holder, desc, engine::TexturePlace::CubeFaceColor);
    }
    flags |= Flag_FaceBuffers;
    if (hasDepth) {
        desc.format = kFormat_Depth;
        desc.pExtra = &zcullMemory;
        record::FreeTexture(pFaceBuffer2);
        pFaceBuffer2 = &record::AllocateTexture(holder, desc, engine::TexturePlace::CubeFaceDepth);
    }
    flags |= Flag_Drawing;
    faceSize = NoFace;
    return true;
}

void CubeTarget::SetUpFaceTexture(RegisteredTextureData& texture, const RegisteredTextureData& allocated, u8 format, u8 samples, u32 size) {
    texture.format = format;
    texture.SetUpShape(DynamicTextureShape::Type_2d, size, size, 1, 1, 0, samples);
    texture.memory = allocated.memory;
    texture.Reregister(nullptr, false);
}

void CubeTarget::BeginTarget(DrawHolder& holder, const RegisteredTextureData& texture, u32 textureLevel, u32 layer, bool hasDepth) {
    RenderBuffer& buffer = GetBuffer();
    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; i++) buffer.SetRenderTargetColor(i, nullptr);
    buffer.SetRenderTargetDepth(nullptr);
    colorTarget.Show(texture, textureLevel, layer);
    buffer.SetRenderTargetColor(0, reinterpret_cast<RenderTargetColor*>(&colorTarget));
    if (hasDepth) {
        depthTarget.Show(faceDepth, 0, 0);
        depthTarget.SetZcullMemory(zcullMemory);
        buffer.SetRenderTargetDepth(reinterpret_cast<RenderTargetDepth*>(&depthTarget));
    }
    WaitForTexture(holder, texture);
    const f32 size = static_cast<f32>(GetSizeAt(texture.shape, textureLevel));
    buffer.SetVirtualSize(size, size);
    buffer.SetPhysicalArea(0.0f, 0.0f, size, size);
    Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + kVirtualTableHeader;
    viewport.bounds = CalcViewportBounds(size, size, GetViewportMode());
    const auto& values = *static_cast<const RenderBufferClearValues*>(engine::GetAddresses().pDefaultClearValues);
    record::SetUpTargets(holder, buffer, viewport, 0, 0, values);
}

bool CubeTarget::BeginFace(DrawHolder& holder, s32 newFace, u32 newLevel, s32 newCubeIndex) {
    if ((flags & Flag_Drawing) == 0) return false;
    const u32 size = GetSizeAt(cube.shape, newLevel) << ((flags & Flag_DoubleSize) != 0 ? 1u : 0u);
    if ((flags & Flag_FaceSizeSet) == 0 || faceSize != static_cast<s32>(size)) {
        if (pFaceBuffer2 != nullptr) SetUpFaceTexture(faceDepth, *static_cast<const DynamicTexture*>(pFaceBuffer2), kFormat_Depth, 0, size);
        if (pFaceBuffer != nullptr) {
            const auto& allocated = *static_cast<const DynamicTexture*>(pFaceBuffer);
            SetUpFaceTexture(faceColor, allocated, allocated.format, allocated.shape.samples, size);
        }
    }
    cubeIndex = newCubeIndex;
    face = newFace;
    level = static_cast<s32>(newLevel);
    faceSize = static_cast<s32>(size);
    if (pFaceBuffer != nullptr) {
        BeginTarget(holder, faceColor, 0, 0, pFaceBuffer2 != nullptr);
    } else {
        BeginTarget(holder, cube, newLevel, static_cast<u32>(newFace + newCubeIndex * static_cast<s32>(kFaceCount)), pFaceBuffer2 != nullptr);
    }
    flags |= Flag_FaceSizeSet;
    return true;
}

void CubeTarget::EndFace(DrawHolder& holder) {
    constexpr s32 kProgram_Plain = 9;
    if ((flags & Flag_Drawing) == 0) return;
    record::PopTarget(holder);
    if (pFaceBuffer != nullptr) {
        record::Sampler shown(true);
        auto& data = reinterpret_cast<TextureSamplerData&>(shown.Get());
        WaitForTexture(holder, faceColor);
        data.Show(faceColor);
        BeginTarget(holder, cube, static_cast<u32>(level), static_cast<u32>(face + cubeIndex * static_cast<s32>(kFaceCount)), false);
        DrawState state;
        record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.cullMode = static_cast<u8>(nvn::Face::None);
        state.flags &= ~1u;
        record::Apply(holder, state);
        SetWholeViewport(holder, GetBuffer());
        const ShaderProgram& program = record::GetSystemProgram(kProgram_Plain);
        record::BindProgram(holder, program);
        DrawWhole(holder, program, data);
        record::PopTarget(holder);
    }
    cubeIndex = NoFace;
    face = NoFace;
    level = NoFace;
}

void CubeTarget::ClearFaces(DrawHolder& holder, u32 index, const f32 (&color)[4]) {
    RenderBuffer& buffer = GetBuffer();
    RenderBufferClearValues values;
    for (auto& clear : values.colors) std::copy(color, color + 4, clear);
    values.depth = 1.0f;
    for (u32 i = 0; i < cube.shape.levels; i++) {
        SetWholeViewport(holder, buffer);
        for (u32 side = 0; side < kFaceCount; side++) {
            for (s32 k = 0; k < RenderBuffer::ColorTargetCount; k++) buffer.SetRenderTargetColor(k, nullptr);
            buffer.SetRenderTargetDepth(nullptr);
            colorTarget.Show(cube, i, index * kFaceCount + side);
            buffer.SetRenderTargetColor(0, reinterpret_cast<RenderTargetColor*>(&colorTarget));
            const f32 size = static_cast<f32>(GetSizeAt(cube.shape, i));
            buffer.SetVirtualSize(size, size);
            buffer.SetPhysicalArea(0.0f, 0.0f, size, size);
            Viewport viewport;
            viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + kVirtualTableHeader;
            viewport.bounds = CalcViewportBounds(size, size, GetViewportMode());
            record::SetUpTargets(holder, buffer, viewport, 1, 1, values);
            record::PopTarget(holder);
        }
    }
}

namespace {

/// The directions a sums' dispatch looks at
struct SumsBlock {
    f32 steps[2] = {};
    f32 weight = 0.0f;   // of a direction: its part of the sphere
    f32 level = 0.0f;
    f32 unk10[20] = {};
};
static_assert(sizeof(SumsBlock) == 0x60);

/// (f_8353fc20)
SumsBlock MakeSumsBlock(s32 kind, u32 size, const f32* pDegrees) {
    constexpr s32 kKind_Texels = 1;
    constexpr f32 kRadians = __builtin_bit_cast(f32, 0x3c8efa35u);
    constexpr f32 kPi = __builtin_bit_cast(f32, 0x40490fdbu);
    constexpr f32 kTwoPi = __builtin_bit_cast(f32, 0x40c90fdbu);
    constexpr f32 kFourPi = __builtin_bit_cast(f32, 0x41490fdbu);
    SumsBlock block;
    u32 count = 0;
    if (kind == kKind_Texels) {
        block.steps[0] = static_cast<f32>(size);
        block.steps[1] = 1.0f / block.steps[0];
        count = size * size * kFaceCount;
    } else {
        block.steps[0] = pDegrees[0] * kRadians;
        block.steps[1] = pDegrees[1] * kRadians;
        count = static_cast<u32>(static_cast<s32>(std::floor(kTwoPi / block.steps[1])) * static_cast<s32>(std::ceil(kPi / block.steps[0])));
    }
    block.weight = kFourPi / static_cast<f32>(count);
    return block;
}

}  // namespace

void CubeTarget::GatherSums(DrawHolder& holder, TextureSamplerData& source, u32 sourceLevel) {
    constexpr s32 kProgram_Sums = 179;
    enum Option : u32 { Option_Source, Option_Id, Option_Kind };
    constexpr s32 kTurnedOn = 1;
    const ShaderProgramVariations& variations = *record::GetSystemProgram(kProgram_Sums).pVariations;
    u32 variation = 0;   // (Option_Source asks for a second texture, which is never given)
    if (computeId == kTurnedOn) variation += variations.GetOptionStride(Option_Id);
    if (sumsKind == kTurnedOn) variation += variations.GetOptionStride(Option_Kind);
    const ShaderProgram& program = *variations.GetVariation(variation);

    const auto* pDegrees = static_cast<const f32*>(engine::GetAddresses().pBlitUnkA);   // 1, 1
    SumsBlock block = MakeSumsBlock(sumsKind, GetSizeAt(source.shape, sourceLevel), pDegrees);
    block.level = static_cast<f32>(sourceLevel);

    record::BindProgram(holder, program);
    record::BindTexture(holder, program, 0, reinterpret_cast<TextureSampler&>(source));
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(holder, sums, program.GetStorageBlockLocation(0), 0);
    const UniformBlock& uniforms = GetUniformRing().Allocate(&block, sizeof block);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(holder, uniforms, program.GetUniformBlockLocation(0), 0);
    nvn::GetProcs().CommandBufferDispatchCompute(holder.pCommands, 1, 1, 1);
}

void CubeTarget::EndDrawing(DrawHolder& holder) {
    if ((flags & Flag_FaceBuffers) == 0) return;
    WaitForTexture(holder, cube);
    record::FreeTexture(pFaceBuffer);
    record::FreeTexture(pFaceBuffer2);
    zcullMemory.offset = 0;
    zcullMemory.pPool = nullptr;
    zcullMemory.pBlock = nullptr;
    flags = static_cast<u8>(flags & ~FaceBufferFlags);
}

void CubeProbeCopy::DrawFace(DrawHolder& holder, TextureSamplerData& source, u32 face, u32 level) {
    constexpr s32 kProgram_Cube = 0x2e;
    constexpr s32 kProgram_CubeArray = 0x2f;
    constexpr u32 kConstant_Level = 3;
    constexpr u32 kConstant_Cube = 4;
    constexpr u32 kConstant_Face = 18;
    const bool isArray = source.shape.type == DynamicTextureShape::Type_CubeArray;
    const ShaderProgram& program = *record::GetSystemProgram(isArray ? kProgram_CubeArray : kProgram_Cube).pVariations->pPrograms;
    record::BindProgram(holder, program);
    const s32 cubeIndex = 0;
    const f32 levelValue = static_cast<f32>(level);
    record::SetConstant(holder, program, kConstant_Cube, &cubeIndex, sizeof cubeIndex);
    record::SetConstant(holder, program, kConstant_Face, &face, sizeof face);
    record::SetConstant(holder, program, kConstant_Level, &levelValue, sizeof levelValue);
    DrawWhole(holder, program, source);
}

void CubeProbeCopy::Draw(DrawHolder& holder) {
    if ((flags & CubeCopyFlag::kEnabled) == 0 || (flags & CubeCopyFlag::kDisabled) != 0) return;
    if (pOwner->unitCount < 2) return;
    auto& source = *reinterpret_cast<TextureSamplerData*>(const_cast<CubeTextureHeader*>(pOwner->GetUnit(sourceIndex).pTexture));
    auto& target = *reinterpret_cast<CubeTarget*>(const_cast<gsys::SlotTextureView*>(pTexture));

    DrawState state;
    record::Initialize(state);
    u32 count = kFaceCount;
    if (weight >= 1.0f) {
        state.flags &= ~1u;
        weight = std::max(weight - 1.0f, weightFloor);
    } else {
        state.flags |= 1u;
        state.blend[0].srcColor = state.blend[0].srcAlpha = static_cast<u8>(nvn::BlendFunc::ConstantAlpha);
        state.blend[0].dstColor = state.blend[0].dstAlpha = static_cast<u8>(nvn::BlendFunc::OneMinusConstantAlpha);
        for (s32 i = 0; i < 3; i++) state.blendColor[i] = 1.0f;
        state.blendColor[3] = weight;
        count = facesPerFrame;
    }
    state.depthTest = 0;
    state.depthWrite = 0;
    record::Apply(holder, state);

    const u32 levels = target.sampler.shape.levels;
    target.BeginDrawing(holder, false, false);
    for (u32 level = 0; level < levels; level++) {
        bool isFirst = true;
        for (u32 i = 0; i < count; i++) {
            const u32 face = (i + firstFace) % kFaceCount;
            if (!target.BeginFace(holder, static_cast<s32>(face), level)) continue;
            if (isFirst) {
                // (the source's size; the viewport is not adjusted as a view's is)
                const f32 size = static_cast<f32>(GetSizeAt(source.shape, level));
                Viewport viewport;
                viewport.bounds = {0.0f, 0.0f, size, size, GetViewportMode(), 0.0f, 1.0f};
                record::SetPlainViewport(holder, viewport, reinterpret_cast<const RenderBuffer&>(target.renderBuffer));
            }
            DrawFace(holder, source, face, level);
            target.EndFace(holder);
            isFirst = false;
        }
    }
    target.EndDrawing(holder);
    firstFace = static_cast<u8>((count + firstFace) % kFaceCount);
}

}  // namespace agl::env
