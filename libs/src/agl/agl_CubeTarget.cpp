#include <algorithm>
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_CubeMap.h"
#include "agl/agl_GameLayer.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_SceneDispatch.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"

// Drawing into the faces of a cube texture, and the copy of the newest captured cube into the one the scene samples

extern "C" const agl::RenderBufferClearValues hr_pDefaultClearValues;

namespace agl::env {

namespace {

constexpr u32 kFaceCount = 6;

u32 GetSizeAt(const DynamicTextureShape& shape, u32 level) { return nn::util::Max<u32>(shape.width >> (level & 31u), 1); }

void WaitForTexture(DrawHolder& holder, const TextureData& texture) {
    record::Barrier(texture, holder, {nn::gfx::BarrierBit_OrderFragments});
}

void SetWholeViewport(DrawHolder& holder, const RenderBuffer& buffer) {
    const Viewport viewport = record::MakeViewport(buffer);
    record::SetViewport(viewport, holder, buffer);
}

void ClearTargets(RenderBuffer& buffer) {
    for (s32 i = 0; i < RenderBuffer::ColorTargetCount; i++) buffer.SetRenderTargetColor(i, nullptr);
    buffer.SetRenderTargetDepth(nullptr);
}

/// The texture on the sphere mesh through the matrix, in the colour, with the bound program (agl_texture_sphere_draw's)
void DrawTextureSphereWith(DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler,
                           const nn::util::MatrixRowMajor4x4f& matrix, const nn::util::Float4& color) {
    constexpr u32 kConstant_Matrix = 0;
    constexpr u32 kConstant_Color = 9;
    constexpr u32 kConstant_IsSwizzled = 11;
    constexpr u8 kSwizzledBit = 1u << 0;
    record::BindTexture(program, holder, 0, sampler);
    record::SetConstant(holder, program, kConstant_Matrix, &matrix, sizeof matrix);
    record::SetConstant(holder, program, kConstant_Color, &color, sizeof color);
    const s32 isSwizzled = (sampler.flags & kSwizzledBit) != 0 ? 1 : 0;
    record::SetConstant(holder, program, kConstant_IsSwizzled, &isSwizzled, sizeof isSwizzled);
    // (the members' names are guesses: this mesh is the unit rectangle)
    const auto& indices = record::GetShapeMeshes().sphere;
    record::BindVertexStates(record::GetShapeVertexArrays().sphere, holder);
    record::BindVertexBuffers(record::GetShapeVertexArrays().sphere, holder);
    record::DrawIndices(indices, holder, indices.primitive, 1);
}

/// The texture over the whole target
void DrawWhole(DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler) {
    // (from the unit rectangle to the screen)
    static constexpr nn::util::MatrixRowMajor4x4f kMatrix = {
        {{2.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}}};
    static constexpr nn::util::Float4 kWhite = {1.0f, 1.0f, 1.0f, 1.0f};
    DrawTextureSphereWith(holder, program, sampler, kMatrix, kWhite);
}

}  // namespace

void DrawTextureSphere(DrawHolder& holder, const ShaderProgram& program, TextureSamplerData& sampler, const nn::util::MatrixRowMajor4x3f& model,
                       const nn::util::MatrixRowMajor4x4f& viewProjection, const nn::util::Float4& color) {
    DrawTextureSphereWith(holder, program, sampler, nn::util::MatrixMultiplyFusedWLast(viewProjection, model), color);
}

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
        desc.format = TextureFormat::D32_Float;
        desc.pExtra = &zcullMemory;
        record::FreeTexture(pFaceBuffer2);
        pFaceBuffer2 = &record::AllocateTexture(holder, desc, engine::TexturePlace::CubeFaceDepth);
    }
    flags |= Flag_Drawing;
    faceSize = NoFace;
    return true;
}

void CubeTarget::SetUpFaceTexture(TextureData& texture, const TextureData& allocated, TextureFormat format,
                                  u8 samples, u32 size) {
    texture.format = format;
    texture.SetUpShape(DynamicTextureShape::Type_2d, size, size, 1, 1, 0, samples);
    texture.memory = allocated.memory;
    texture.Reregister(nullptr, false);
}

void CubeTarget::BeginTarget(DrawHolder& holder, const TextureData& texture, u32 textureLevel, u32 layer, bool hasDepth) {
    BeginTargetWith(holder, texture, textureLevel, layer, hasDepth ? &faceDepth : nullptr, &zcullMemory, true, nullptr);
}

void CubeTarget::BeginTargetWith(DrawHolder& holder, const TextureData& texture, u32 textureLevel, u32 layer, const TextureData* pDepth,
                                 const GPUMemAddress* pZcull, bool waits, const f32* pClearColor) {
    RenderBuffer& buffer = GetBuffer();
    ClearTargets(buffer);
    colorTarget.Show(texture, textureLevel, layer);
    buffer.SetRenderTargetColor(0, reinterpret_cast<RenderTargetColor*>(&colorTarget));
    if (pDepth != nullptr) {
        depthTarget.Show(*pDepth, 0, 0);
        depthTarget.SetZcullMemory(*pZcull);
        buffer.SetRenderTargetDepth(reinterpret_cast<RenderTargetDepth*>(&depthTarget));
    }
    if (waits) WaitForTexture(holder, texture);
    const f32 size = static_cast<f32>(GetSizeAt(texture.shape, textureLevel));
    buffer.SetVirtualSize(size, size);
    buffer.SetPhysicalArea(0.0f, 0.0f, size, size);
    const Viewport viewport = record::MakeViewport(size, size);
    if (pClearColor == nullptr) {
        const auto& values = hr_pDefaultClearValues;
        record::SetUpTargets(buffer, holder, viewport, 0, 0, values);
        return;
    }
    RenderBufferClearValues values;
    for (auto& color : values.colors) {
        for (s32 i = 0; i < 4; i++) color[i] = pClearColor[i];
    }
    values.depth = 1.0f;
    values.stencil = 0;
    record::SetUpTargets(buffer, holder, viewport, 1, RenderBufferClearFlag::kColor0, values);
}

bool CubeTarget::BeginFace(DrawHolder& holder, s32 newFace, u32 newLevel, s32 newCubeIndex) {
    if ((flags & Flag_Drawing) == 0) return false;
    const u32 size = GetSizeAt(cube.shape, newLevel) << ((flags & Flag_DoubleSize) != 0 ? 1u : 0u);
    if ((flags & Flag_FaceSizeSet) == 0 || faceSize != static_cast<s32>(size)) {
        if (pFaceBuffer2 != nullptr) SetUpFaceTexture(faceDepth, *static_cast<const DynamicTexture*>(pFaceBuffer2), TextureFormat::D32_Float, 0, size);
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

void CubeTarget::EndFace(DrawHolder& holder, bool isFlipped) {
    static_cast<void>(isFlipped);
    if ((flags & Flag_Drawing) == 0) return;
    record::PopTarget(holder);
    if (pFaceBuffer != nullptr) {
        record::Sampler shown(true);
        auto& data = shown.Get();
        WaitForTexture(holder, faceColor);
        data.Show(faceColor);
        BeginTarget(holder, cube, static_cast<u32>(level), static_cast<u32>(face + cubeIndex * static_cast<s32>(kFaceCount)), false);
        DrawState state;
        record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.cullMode = static_cast<u8>(nn::gfx::Face::None);
        state.flags &= ~1u;
        record::Apply(state, holder);
        SetWholeViewport(holder, GetBuffer());
        const ShaderProgram& program = record::GetSystemProgram(SystemShaderProgram::Texture);
        record::BindProgram(program, holder);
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
            const Viewport viewport = record::MakeViewport(size, size);
            record::SetUpTargets(buffer, holder, viewport, 1, 1, values);
            record::PopTarget(holder);
        }
    }
}

/// A cube's level blurred into a level of this one
struct CubeTarget::BlurStep {
    f32 amount = 0.0f;
    TextureSamplerData* pSource = nullptr;
    u32 sourceCube = 0;
    u32 sourceLevel = 0;
    u32 toCube = 0;
    u32 toLevel = 0;
    u32 times = 1;
};

namespace {

constexpr u32 kSamplerDirty_Filter = 1u << 2;
constexpr u32 kSamplerDirty_Lod = 1u << 3;

/// Samples all levels until it is put back
class AllLevels {
public:
    AllLevels(TextureSamplerData& sampler, u8 mipFilter) : m_Sampler(sampler), m_Desc(sampler.desc) {
        sampler.desc.minLod = 0.0f;
        sampler.desc.maxLod = static_cast<f32>(sampler.shape.levels);
        sampler.desc.lodBias = 0.0f;
        sampler.desc.magFilter = sampler.desc.minFilter = 1;
        sampler.desc.mipFilter = mipFilter;
        sampler.dirty |= kSamplerDirty_Lod | kSamplerDirty_Filter;
    }
    ~AllLevels() {
        m_Sampler.desc.minLod = m_Desc.minLod;
        m_Sampler.desc.maxLod = m_Desc.maxLod;
        m_Sampler.desc.lodBias = m_Desc.lodBias;
        m_Sampler.desc.magFilter = m_Desc.magFilter;
        m_Sampler.desc.minFilter = m_Desc.minFilter;
        m_Sampler.desc.mipFilter = m_Desc.mipFilter;
        m_Sampler.dirty |= kSamplerDirty_Lod | kSamplerDirty_Filter;
    }
    AllLevels(const AllLevels&) = delete;
    AllLevels& operator=(const AllLevels&) = delete;

private:
    TextureSamplerData& m_Sampler;
    SamplerDesc m_Desc;
};

void ApplyBlurState(DrawHolder& holder) {
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.cullMode = static_cast<u8>(nn::gfx::Face::None);
    state.flags &= ~1u;
    record::Apply(state, holder);
}

/// A face of a cube's level, blurred in one direction: of a cube or of an array (cube_face_blur_draw; of an array
/// cube_array_face_blur_draw)
void DrawBlurredFaceOf(DrawHolder& holder, bool isArray, f32 amount, TextureSamplerData& source, u32 cube, u32 level, u32 face,
                       const nn::util::Float2& direction) {
    enum Constant : u32 {
        Constant_IsSwizzled, Constant_Face, Constant_Cube, Constant_Level, Constant_Size, Constant_Amount, Constant_Direction
    };
    constexpr u8 kSwizzledBit = 1u << 0;
    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::CubemapGaussian);
    const ShaderProgram& program = isArray ? *variations.pPrograms : *variations.pDefault;

    record::BindProgram(program, holder);
    record::BindTexture(program, holder, 0, source);
    const auto set = [&](Constant constant, const auto& value) { record::SetConstant(holder, program, constant, &value, sizeof value); };
    const s32 isSwizzled = (source.flags & kSwizzledBit) != 0 ? 1 : 0;
    set(Constant_IsSwizzled, isSwizzled);
    set(Constant_Level, static_cast<f32>(level));
    set(Constant_Face, face);
    if (isArray) set(Constant_Cube, cube);
    set(Constant_Amount, amount);
    set(Constant_Size, static_cast<f32>(GetSizeAt(source.shape, level)));
    set(Constant_Direction, direction);
    const auto& indices = record::GetShapeMeshes().sphere;
    record::BindVertexStates(record::GetShapeVertexArrays().sphere, holder);
    record::BindVertexBuffers(record::GetShapeVertexArrays().sphere, holder);
    record::DrawIndices(indices, holder, indices.primitive, 1);
}

constexpr nn::util::Float2 kBlurSide = {1.0f, 0.0f};
constexpr nn::util::Float2 kBlurDown = {0.0f, 1.0f};
// (the directions' table: 2 to the side, 3 down)
constexpr s32 kDirection_Side = 2;

void DrawBlurredFace(DrawHolder& holder, f32 amount, TextureSamplerData& source, u32 cube, u32 level, u32 face, bool isDown) {
    const bool isArray = source.shape.type != DynamicTextureShape::Type_Cube;
    DrawBlurredFaceOf(holder, isArray, amount, source, cube, level, face, isDown ? kBlurDown : kBlurSide);
}

}  // namespace

void CubeTarget::BeginColorTarget(DrawHolder& holder, const TextureData& texture, u32 textureLevel, u32 layer) {
    RenderBuffer& buffer = GetBuffer();
    ClearTargets(buffer);
    colorTarget.Show(texture, textureLevel, layer);
    buffer.SetRenderTargetColor(0, reinterpret_cast<RenderTargetColor*>(&colorTarget));
    const f32 size = static_cast<f32>(GetSizeAt(texture.shape, textureLevel));
    buffer.SetVirtualSize(size, size);
    buffer.SetPhysicalArea(0.0f, 0.0f, size, size);
    const Viewport viewport = record::MakeViewport(size, size);
    const auto& values = hr_pDefaultClearValues;
    record::SetUpTargets(buffer, holder, viewport, 0, 0, values);
}

void DrawBlurredCubeFace(f32 amount, DrawHolder& holder, TextureSamplerData& source, u32 level, u32 face, s32 direction) {
    DrawBlurredFaceOf(holder, false, amount, source, 0, level, face, direction == kDirection_Side ? kBlurSide : kBlurDown);
}

void DrawBlurredArrayFace(f32 amount, DrawHolder& holder, TextureSamplerData& source, u32 cube, u32 level, u32 face, s32 direction) {
    DrawBlurredFaceOf(holder, true, amount, source, cube, level, face, direction == kDirection_Side ? kBlurSide : kBlurDown);
}

/// To the side into the temporary cube, then down into this one (cube_target_blur_with)
void CubeTarget::BlurWith(DrawHolder& holder, TextureSamplerData& source, TextureSamplerData& temporary, u32 sourceCube, u32 sourceLevel,
                          u32 toCube, u32 toLevel, f32 amount) {
    for (u32 side = 0; side < kFaceCount; side++) {
        BeginColorTarget(holder, temporary, 0, side);
        if (side == 0) SetWholeViewport(holder, GetBuffer());
        DrawBlurredFace(holder, amount, source, sourceCube, sourceLevel, side, false);
        record::PopTarget(holder);
    }
    WaitForTexture(holder, temporary);
    for (u32 side = 0; side < kFaceCount; side++) {
        BeginColorTarget(holder, cube, toLevel, toCube * kFaceCount + side);
        if (side == 0) SetWholeViewport(holder, GetBuffer());
        DrawBlurredFace(holder, amount, temporary, 0, 0, side, true);
        record::PopTarget(holder);
    }
    WaitForTexture(holder, cube);
}

/// (f_80275cc0)
void CubeTarget::Blur(DrawHolder& holder, const BlurStep& step) {
    record::Sampler shown(true);
    auto& temporary = shown.Get();
    temporary.desc.magFilter = temporary.desc.minFilter = 1;
    temporary.desc.mipFilter = 0;
    temporary.dirty |= kSamplerDirty_Filter;

    DynamicTextureDesc desc;
    desc.format = cube.format;
    desc.type = DynamicTextureShape::Type_Cube;
    desc.width = desc.height = GetSizeAt(step.pSource->shape, step.sourceLevel);
    void* pTexture = &record::AllocateTexture(holder, desc, engine::TexturePlace::CubeBlur);
    temporary.Show(*static_cast<const DynamicTexture*>(pTexture));
    BlurWith(holder, *step.pSource, temporary, step.sourceCube, step.sourceLevel, step.toCube, step.toLevel, step.amount);
    record::FreeTexture(pTexture);
    if (step.times <= 1) return;

    // Once more and more, from the level itself
    BlurStep again = step;
    again.pSource = &sampler;
    again.sourceCube = step.toCube;
    again.sourceLevel = step.toLevel;
    desc.width = desc.height = GetSizeAt(cube.shape, step.toLevel);
    pTexture = &record::AllocateTexture(holder, desc, engine::TexturePlace::CubeBlurAgain);
    temporary.Show(*static_cast<const DynamicTexture*>(pTexture));
    for (u32 i = 1; i < step.times; i++) {
        BlurWith(holder, *again.pSource, temporary, again.sourceCube, again.sourceLevel, again.toCube, again.toLevel, again.amount);
    }
    record::FreeTexture(pTexture);
}

void CubeTarget::BlurLevels(DrawHolder& holder, f32 amount, u32 index, u32 firstLevel, u32 levelEnd, u32 times) {
    const u32 levels = cube.shape.levels;
    if (firstLevel >= levels) return;
    const AllLevels allLevels(sampler, 1);
    ApplyBlurState(holder);
    for (u32 i = firstLevel; i < nn::util::Min(levelEnd, levels); i++) {
        BlurStep step;
        step.amount = times != 0 ? amount : 0.0f;
        step.pSource = &sampler;
        step.sourceCube = step.toCube = index;
        step.sourceLevel = i - 1;
        step.toLevel = i;
        step.times = nn::util::Max<u32>(times, 1);
        Blur(holder, step);
    }
}

void CubeTarget::CopyBlurred(DrawHolder& holder, TextureSamplerData& source, u32 times) {
    constexpr f32 kAmount = 0.7f;
    constexpr f32 kAmountOfEach = 0.3f;
    ApplyBlurState(holder);
    const AllLevels allLevels(sampler, 2);
    BlurStep step;
    step.amount = times != 0 ? nn::util::math::fma(static_cast<f32>(times), kAmountOfEach, kAmount) : 0.0f;
    step.pSource = &source;
    step.times = nn::util::Max<u32>(times, 1);
    Blur(holder, step);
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
        count = static_cast<u32>(static_cast<s32>(nn::util::math::floor(kTwoPi / block.steps[1])) * static_cast<s32>(nn::util::math::ceil(kPi / block.steps[0])));
    }
    block.weight = kFourPi / static_cast<f32>(count);
    return block;
}

}  // namespace

void CubeTarget::GatherSums(DrawHolder& holder, TextureSamplerData& source, u32 sourceLevel) {
    enum Option : u32 { Option_Source, Option_Id, Option_Kind };
    constexpr s32 kTurnedOn = 1;
    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::CubemapSh);
    u32 variation = 0;   // (Option_Source asks for a second texture, which is never given)
    if (computeId == kTurnedOn) variation += variations.GetOptionStride(Option_Id);
    if (sumsKind == kTurnedOn) variation += variations.GetOptionStride(Option_Kind);
    const ShaderProgram& program = *variations.GetVariation(variation);

    const auto* pDegrees = engine::pBlitUnkA;   // 1, 1
    SumsBlock block = MakeSumsBlock(sumsKind, GetSizeAt(source.shape, sourceLevel), pDegrees);
    block.level = static_cast<f32>(sourceLevel);

    record::BindProgram(program, holder);
    record::BindTexture(program, holder, 0, source);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(sums, holder, program.GetStorageBlockLocation(0), 0);
    const UniformBlock& uniforms = GetUniformRing().Allocate(&block, sizeof block);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(uniforms, holder, program.GetUniformBlockLocation(0), 0);
    nn::gfx::CommandBuffer(holder.pCommands).Dispatch(1, 1, 1);
}

// (Place and the flush are inlined in the game; the second memory is set as f_8353d3e0 sets it)
void CubeTarget::ShowCube() {
    cube.Place(GPUMemAddress(cubeMemory), 0);
    if (cubeSecondMemory.pPool != nullptr) cube.secondMemory = GPUMemAddress(cubeSecondMemory);
    cube.FlushCpuCache(0, cube.shape.size);
    sampler.Show(cube);
    flags |= Flag_CubeShown;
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

void DrawCubeFace(f32 level, DrawHolder& holder, TextureSamplerData& source, const nn::util::MatrixRowMajor4x3f& model,
                  const nn::util::MatrixRowMajor4x4f& viewProjection, u32 face) {
    enum class Constant : u32 { Level = 3, Cube = 4, Face = 18 };
    constexpr f32 kDefaultLevel = -1.0f;
    static constexpr nn::util::Float4 kWhite = {1.0f, 1.0f, 1.0f, 1.0f};
    const bool isArray = source.shape.type == DynamicTextureShape::Type_CubeArray;
    const ShaderProgramVariations& variations =
        record::GetSystemProgramVariations(isArray ? SystemShaderProgram::TextureCubeMapArray : SystemShaderProgram::TextureCubeMap);
    const ShaderProgram& program = level != kDefaultLevel ? *variations.pPrograms : *variations.pDefault;
    record::BindProgram(program, holder);
    const s32 cubeIndex = 0;
    record::SetConstant(holder, program, Constant::Cube, &cubeIndex, sizeof cubeIndex);
    record::SetConstant(holder, program, Constant::Face, &face, sizeof face);
    record::SetConstant(holder, program, Constant::Level, &level, sizeof level);
    DrawTextureSphere(holder, program, source, model, viewProjection, kWhite);
}

namespace {

/// A cube's face over the whole target, as the game draws it: the sphere scaled by 2 (the model pass_env_cube_face_table
/// sets once), no view
void DrawWholeCubeFace(DrawHolder& holder, TextureSamplerData& source, u32 face, u32 level) {
    static constexpr nn::util::MatrixRowMajor4x3f kModel = {{{2.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f, 0.0f}}};
    static constexpr nn::util::MatrixRowMajor4x4f kIdentity = {
        {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}}};
    DrawCubeFace(static_cast<f32>(level), holder, source, kModel, kIdentity, face);
}

}  // namespace

void CubeProbeCopy::DrawFace(DrawHolder& holder, TextureSamplerData& source, u32 face, u32 level) { DrawWholeCubeFace(holder, source, face, level); }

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
        weight = nn::util::Max(weight - 1.0f, weightFloor);
    } else {
        state.flags |= 1u;
        state.blend[0].srcColor = state.blend[0].srcAlpha = static_cast<u8>(nn::gfx::BlendFunc::ConstantAlpha);
        state.blend[0].dstColor = state.blend[0].dstAlpha = static_cast<u8>(nn::gfx::BlendFunc::OneMinusConstantAlpha);
        for (s32 i = 0; i < 3; i++) state.blendColor[i] = 1.0f;
        state.blendColor[3] = weight;
        count = facesPerFrame;
    }
    state.depthTest = 0;
    state.depthWrite = 0;
    record::Apply(state, holder);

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
                viewport.bounds = {0.0f, 0.0f, size, size, agl::s_ViewportMode, 0.0f, 1.0f};
                record::SetPlainViewport(viewport, holder, target.renderBuffer);
            }
            DrawFace(holder, source, face, level);
            target.EndFace(holder);
            isFirst = false;
        }
    }
    target.EndDrawing(holder);
    firstFace = static_cast<u8>((count + firstFace) % kFaceCount);
}

namespace {

/// The target becomes the buffer's only one, its whole area is drawn to
void BeginWhole(DrawHolder& holder, RenderBuffer& buffer, RenderTargetColor& target) {
    const record::Size size = record::GetSize(target);
    ClearTargets(buffer);
    buffer.SetVirtualSize(size.width, size.height);
    buffer.SetPhysicalArea(0.0f, 0.0f, size.width, size.height);
    buffer.SetRenderTargetColor(0, &target);
    record::BeginTargets(buffer, holder, 0);
    SetWholeViewport(holder, buffer);
}

void DrawRectangle(DrawHolder& holder) {
    const auto& indices = record::GetShapeMeshes().sphere;
    record::BindVertexStates(record::GetShapeVertexArrays().sphere, holder);
    record::BindVertexBuffers(record::GetShapeVertexArrays().sphere, holder);
    record::DrawIndices(indices, holder, indices.primitive, 1);
}

/// What the programs below read of a cube's face
void SetFaceConstants(DrawHolder& holder, const ShaderProgram& program, u32 face, f32 level, f32 size) {
    enum Constant : u32 { Constant_0 = 0, Constant_Level = 1, Constant_Face = 2, Constant_Size = 4 };
    const s32 zero = 0;
    record::SetConstant(holder, program, Constant_0, &zero, sizeof zero);
    record::SetConstant(holder, program, Constant_Face, &face, sizeof face);
    record::SetConstant(holder, program, Constant_Level, &level, sizeof level);
    record::SetConstant(holder, program, Constant_Size, &size, sizeof size);
}

/// A cube's face, changed by the unit's reduced pixel
void DrawChangedFace(DrawHolder& holder, const CubeUnit& unit, TextureSamplerData& source, TextureSamplerData& reduced, u32 face, u32 level,
                     f32 size) {
    enum Constant : u32 { Constant_5 = 5, Constant_6 = 6 };
    const ShaderProgramVariations& variations = record::GetSystemProgramVariations(SystemShaderProgram::CubemapHdrEncode);
    const s32 kind = static_cast<s32>(unit.unk29d0);
    const ShaderProgram& program = kind <= 1 ? *variations.pDefault : *variations.GetVariation(static_cast<u32>(kind - 2));
    record::BindProgram(program, holder);
    record::BindTexture(program, holder, 0, source);
    record::BindTexture(program, holder, 1, reduced);
    SetFaceConstants(holder, program, face, static_cast<f32>(level), size);
    record::SetConstant(holder, program, Constant_5, &unit.unk29d4, sizeof unit.unk29d4);
    record::SetConstant(holder, program, Constant_6, &unit.unk29d8, sizeof unit.unk29d8);
    DrawRectangle(holder);
}

}  // namespace

/// The six faces, drawn into a layer each (f_83540640)
void CubeTargetRef::DrawFaces(DrawHolder& holder, const DynamicTexture& to) {
    TextureSamplerData& source = pTarget->sampler;
    RenderBuffer& buffer = pTarget->GetBuffer();
    const ShaderProgram& program = *record::GetSystemProgramVariations(SystemShaderProgram::CubemapHeadExtract).pDefault;
    record::LocalColorTarget target;
    target.SetTexture(&to);
    auto& data = target.Get();
    for (u32 face = 0; face < kFaceCount; face++) {
        if (data.layer != face) {
            data.layer = static_cast<u16>(face);
            data.dirty |= TargetData::Dirty_Layer;
        }
        BeginWhole(holder, buffer, target.Get());
        record::BindProgram(program, holder);
        record::BindTexture(program, holder, 0, source);
        SetFaceConstants(holder, program, face, 0.0f, static_cast<f32>(GetSizeAt(source.shape, 0)));
        DrawRectangle(holder);
        record::PopTarget(holder);
        ClearTargets(buffer);
    }
    WaitForTexture(holder, to);
}

/// The faces become smaller by four until one pixel is left, which is copied (f_83540bb0)
void CubeTargetRef::Reduce(DrawHolder& holder, const TextureData& to) {
    enum Constant : u32 { Constant_0, Constant_Size };
    RenderBuffer& buffer = pTarget->GetBuffer();
    void* pLast = nullptr;
    u32 size = GetSizeAt(faces.shape, 0);
    do {
        const bool isFirst = pLast == nullptr;
        const ShaderProgram& program =
            *record::GetSystemProgramVariations(isFirst ? SystemShaderProgram::CubemapHeadConvoluteFirst : SystemShaderProgram::CubemapHeadConvoluteOther).pDefault;
        const u32 fromSize = size;
        size = (fromSize + 3) >> 2;
        DynamicTextureDesc desc;
        desc.format = to.format;
        desc.width = desc.height = size;
        void* pTexture = &record::AllocateTexture(holder, desc, isFirst ? engine::TexturePlace::CubeReduceFaces : engine::TexturePlace::CubeReduce);
        record::LocalColorTarget target;
        target.SetTexture(pTexture);
        BeginWhole(holder, buffer, target.Get());
        record::BindProgram(program, holder);
        if (!isFirst) drawn.Show(*static_cast<const DynamicTexture*>(pLast));
        record::BindTexture(program, holder, 0, isFirst ? faces : drawn);
        const s32 zero = 0;
        const f32 sizeValue = static_cast<f32>(fromSize);
        record::SetConstant(holder, program, Constant_0, &zero, sizeof zero);
        record::SetConstant(holder, program, Constant_Size, &sizeValue, sizeof sizeValue);
        DrawRectangle(holder);
        record::PopTarget(holder);
        WaitForTexture(holder, *static_cast<const DynamicTexture*>(pTexture));
        record::FreeTexture(pLast);
        ClearTargets(buffer);
        pLast = pTexture;
    } while (size != 1);
    gsys::CopyTexture(holder, *static_cast<const DynamicTexture*>(pLast), reinterpret_cast<const DynamicTexture&>(to), 0, 0);
    record::FreeTexture(pLast);
}

void CubeTargetRef::CopyTo(CubeTarget& to, DrawHolder& holder, u32 index, CubeUnit& unit) {
    TextureSamplerData& source = pTarget->sampler;
    if (unit.unk29d0 != 0) {
        DynamicTextureDesc desc;
        desc.format = TextureFormat::R16_Float;
        desc.type = DynamicTextureShape::Type_2dArray;
        desc.width = desc.height = GetSizeAt(source.shape, 0);
        desc.depth = kFaceCount;
        void* pTexture = &record::AllocateTexture(holder, desc, engine::TexturePlace::CubeReduceLayers);
        faces.Show(*static_cast<const DynamicTexture*>(pTexture));
        ApplyBlurState(holder);
        DrawFaces(holder, *static_cast<const DynamicTexture*>(pTexture));
        Reduce(holder, unit.reduced);
        reduced.Show(unit.reduced);
        record::FreeTexture(pTexture);
    }

    to.BeginDrawing(holder, false, true);
    RenderBuffer& buffer = to.GetBuffer();
    const u32 levels = to.sampler.shape.levels;
    for (u32 level = 0; level < levels; level++) {
        const u32 size = GetSizeAt(source.shape, level);
        DynamicTextureDesc desc;
        desc.format = TextureFormat::R8_G8_B8_A8_Unorm;
        desc.width = desc.height = size;
        void* pTexture = &record::AllocateTexture(holder, desc, engine::TexturePlace::CubeCopyLevel);
        record::LocalColorTarget target;
        target.SetTexture(pTexture);
        drawn.Show(*static_cast<const DynamicTexture*>(pTexture));
        for (u32 face = 0; face < kFaceCount; face++) {
            BeginWhole(holder, buffer, target.Get());
            ApplyBlurState(holder);
            if (unit.unk29d0 == 0) {
                DrawWholeCubeFace(holder, source, face, level);
            } else {
                DrawChangedFace(holder, unit, source, reduced, face, level, static_cast<f32>(size));
            }
            record::PopTarget(holder);
            ClearTargets(buffer);
            WaitForTexture(holder, drawn);

            to.BeginFace(holder, static_cast<s32>(face), level, static_cast<s32>(index));
            SetWholeViewport(holder, buffer);
            ApplyBlurState(holder);
            if (unit.output.isOn == 1) {
                unit.output.DrawTable(holder);
                unit.output.Draw(holder, 0, buffer, drawn);
            } else {
                const ShaderProgram& program = record::GetSystemProgram(SystemShaderProgram::Texture);
                record::BindProgram(program, holder);
                DrawWhole(holder, program, drawn);
            }
            to.EndFace(holder);
        }
        record::FreeTexture(pTexture);
    }
    to.EndDrawing(holder);
}

}  // namespace agl::env
