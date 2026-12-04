#include "agl/agl_CubeFilter.h"

#include <algorithm>
#include <cmath>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

// The rougher levels of a cube texture: all six faces of a level are drawn at once

namespace agl::env {

namespace {

constexpr u32 kFaceCount = 6;
constexpr s32 kProgram_Blur = 182;
constexpr s32 kProgram_Levels = 183;
constexpr u32 kMaxSamples = 32;
constexpr f32 kPi = 3.1415927f;
constexpr f32 kFourPi = 12.566371f;
constexpr f32 kTwoPi = 6.2831855f;

/// For each face what a point's x and y on it and the face itself add to the direction
constexpr f32 kFaceAxes[kFaceCount * 3][4] = {
    {0.0f, 1.0f, 0.0f, 0.0f},  {0.0f, 0.0f, 1.0f, 0.0f},  {-1.0f, 0.0f, 0.0f, 0.0f},
    {0.0f, -1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},  {1.0f, 0.0f, 0.0f, 0.0f},
    {1.0f, 0.0f, 0.0f, 0.0f},  {0.0f, 1.0f, 0.0f, 0.0f},  {0.0f, 0.0f, -1.0f, 0.0f},
    {1.0f, 0.0f, 0.0f, 0.0f},  {0.0f, -1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},
    {1.0f, 0.0f, 0.0f, 0.0f},  {0.0f, 0.0f, 1.0f, 0.0f},  {0.0f, 1.0f, 0.0f, 0.0f},
    {-1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f},  {0.0f, -1.0f, 0.0f, 0.0f},
};

struct LevelsBlock {
    f32 axes[kFaceCount * 3][4] = {};
    f32 cubeIndex = 0.0f;   // +0x120
    u32 unk124[3] = {};
};
static_assert(sizeof(LevelsBlock) == 0x130);

struct BlurBlock {
    u32 unk00 = 0;
    f32 sampleCount = 0.0f;   // +0x04
    u32 unk08[2] = {};
    f32 cubeIndex = 0.0f;     // +0x10
    u32 unk14[3] = {};
    f32 axes[kFaceCount * 3][4] = {};
};
static_assert(sizeof(BlurBlock) == 0x140);

struct SamplesBlock {
    struct Direction {
        f32 level = 0.0f;
        f32 direction[3] = {};
    };
    f32 inverseWeight = 1.0f;
    u32 unk04[3] = {};
    Direction directions[kMaxSamples];   // +0x010
    f32 weights[kMaxSamples][4] = {};    // +0x210
};
static_assert(NN_OFFSETOF(SamplesBlock, weights) == 0x210);
static_assert(sizeof(SamplesBlock) == 0x410);

const ShaderProgram& GetProgram(s32 index, const TextureSamplerData& cube, bool isBlur) {
    const ShaderProgram& base = record::GetSystemProgram(index);
    const char* const pIsArray = cube.shape.type == DynamicTextureShape::Type_CubeArray ? "1" : "0";
    s32 found = 0;
    if (isBlur) {
        const char* const ppNames[] = {"ENABLE_GPU_CALC", "USE_CUBEARRAY"};
        const char* const ppValues[] = {"0", pIsArray};
        found = base.pVariations->FindVariation(2, ppNames, ppValues, base.variation);
    } else {
        const char* const pName = "USE_CUBEARRAY";
        found = base.pVariations->FindVariation(1, &pName, &pIsArray, base.variation);
    }
    return *base.pVariations->GetVariation(found > 0 ? static_cast<u32>(found) : 0);
}

void BindUniforms(DrawHolder& holder, const ShaderProgram& program, u32 slot, const void* pData, u64 size) {
    const UniformBlock& block = GetUniformRing().Allocate(pData, size);
    record::ResolveProgram(program.state.lock, program);
    record::BindBlock(holder, block, program.GetUniformBlockLocation(slot), 0);
}

/// The six faces of a cube as six targets
class FaceTargets {
public:
    FaceTargets(const TextureSamplerData& cube, u32 cubeIndex) : m_pCube(&cube), m_FirstLayer(cubeIndex * kFaceCount) {
        for (u32 i = 0; i < kFaceCount; i++) {
            GetData(i).Show(cube, 0, m_FirstLayer + i);
            m_Buffer.buffer.SetRenderTargetColor(static_cast<s32>(i), &m_Targets[i].Get());
        }
    }
    void Draw(DrawHolder& holder, u32 level) {
        for (u32 i = 0; i < kFaceCount; i++) m_Targets[i].Get().SetMipLevel(level);
        const f32 size = static_cast<f32>(std::max<u32>(m_pCube->shape.width, 1) >> level);
        m_Buffer.SetSize({size, size});
        record::PushTarget(holder, m_Buffer.buffer, nullptr);
        record::SetTargets(holder, m_Buffer.buffer, (1u << kFaceCount) - 1, 0);
        record::SetViewport(holder, m_Buffer.viewport, m_Buffer.buffer);
    }
    void Wait(DrawHolder& holder) {
        record::Barrier(holder, m_Buffer.buffer, {nvn::BarrierBits_OrderFragments});
    }

private:
    TargetData& GetData(u32 i) { return reinterpret_cast<TargetData&>(m_Targets[i].Get()); }

    const TextureSamplerData* m_pCube;
    u32 m_FirstLayer;
    record::LocalColorTarget m_Targets[kFaceCount];
    record::LocalBuffer m_Buffer;
};

void DrawRectangle(DrawHolder& holder) {
    const auto& indices = reinterpret_cast<const IndexStream&>(record::GetShapeMeshes().sphere);
    record::BindVertexStates(holder, record::GetShapeVertexArrays().screenQuad);
    record::BindVertexBuffers(holder, record::GetShapeVertexArrays().screenQuad);
    record::DrawIndices(holder, indices, indices.primitive, 1);
}

f32 ReverseBits(u32 value) {
    u32 reversed = 0;
    for (u32 i = 0; i < 32; i++) reversed |= ((value >> i) & 1u) << (31 - i);
    return static_cast<f32>(reversed);
}

/// A direction around the normal (0, 0, 1) and where it is reflected to (GGX)
struct Sample {
    f32 cosine;         // of the half vector
    f32 light[3];       // the reflected direction: x, y and z - 0
    f32 lightCosine;

    Sample(u32 index, u32 count, f32 alphaSquaredMinusOne) {
        const f32 first = ReverseBits(index) * 2.3283064365386963e-10f;
        cosine = std::sqrt((1.0f - first) / std::fma(alphaSquaredMinusOne, first, 1.0f));
        const f32 sine = std::sqrt(std::fma(-cosine, cosine, 1.0f));
        const f32 angle = static_cast<f32>(index) / static_cast<f32>(count) * kTwoPi;
        const f32 x = sine * std::cos(angle);
        const f32 y = sine * std::sin(angle);
        // (the sums with a factor 0 are the game's)
        f32 twice = cosine + std::fma(x, 0.0f, y * 0.0f);
        twice += twice;
        light[0] = x * twice;
        light[1] = y * twice;
        light[2] = cosine * twice + -1.0f;
        lightCosine = light[2] + std::fma(light[0], 0.0f, light[1] * 0.0f);
    }
};

u32 CountSamples(u32 count, f32 alphaSquaredMinusOne) {
    u32 used = 0;
    for (u32 i = 0; i < count; i++) used += Sample(i, count, alphaSquaredMinusOne).lightCosine > 0.0f ? 1 : 0;
    return used;
}

void MakeSamples(SamplesBlock& block, f32 roughness, u32 count, u32 width) {
    const f32 alpha = roughness * roughness;
    const f32 alphaSquaredMinusOne = std::fma(alpha, alpha, -1.0f);
    // As many tries as it takes for count samples to be above the surface
    u32 tries = count;
    while (true) {
        const u32 used = CountSamples(tries, alphaSquaredMinusOne);
        if (tries < count + kMaxSamples && used < count) tries++;
        if (used >= count || tries >= count + kMaxSamples) break;
    }
    const f32 texelAngle = kFourPi / (static_cast<f32>(width) * static_cast<f32>(width * 6));
    const f32 alphaSquared = alpha * alpha;
    f32 total = 0.0f;
    u32 made = 0;
    for (u32 i = 0; i < tries && made < count; i++) {
        const Sample sample(i, tries, alphaSquaredMinusOne);
        if (!(sample.lightCosine > 0.0f)) continue;
        const f32 cosineSquared = sample.cosine * sample.cosine;
        const f32 base = std::fma(cosineSquared, alphaSquared + -1.0f, 1.0f);
        const f32 density = alphaSquared / (base * kPi * base);
        const f32 probability = sample.cosine * density / (sample.cosine * 4.0f) * static_cast<f32>(count);
        const f32 level = std::fma(std::log(1.0f / probability / texelAngle) * 1.442695f, 0.5f, 1.0f);
        SamplesBlock::Direction& direction = block.directions[made];
        direction.level = level <= 0.0f ? 0.0f : level;
        std::copy(sample.light, sample.light + 3, direction.direction);
        block.weights[made][0] = sample.lightCosine;
        total += sample.lightCosine;
        made++;
    }
    block.inverseWeight = total > 0.0f ? 1.0f / total : 1.0f;
}

}  // namespace

void MakeCubeLevels(DrawHolder& holder, TextureSamplerData& cube, u32 cubeIndex, u32 firstLevel, u32 levelEnd) {
    const u32 levels = cube.shape.levels;
    if (firstLevel >= levels) return;
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    state.cullMode = static_cast<u8>(nvn::Face::None);
    record::Apply(holder, state);
    FaceTargets targets(cube, cubeIndex);

    const ShaderProgram& program = GetProgram(kProgram_Levels, cube, false);
    record::BindProgram(holder, program);
    const SamplerDesc oldDesc = cube.desc;
    const auto change = [&](u32 bits) { cube.dirty |= bits; };
    cube.desc.minLod = 0.0f;
    cube.desc.maxLod = static_cast<f32>(levels);
    cube.desc.lodBias = 0.0f;
    change(8);
    cube.desc.magFilter = cube.desc.minFilter = cube.desc.mipFilter = 1;
    change(4);
    record::BindTexture(holder, program, 0, reinterpret_cast<TextureSampler&>(cube));

    LevelsBlock block;
    std::copy(&kFaceAxes[0][0], &kFaceAxes[0][0] + kFaceCount * 12, &block.axes[0][0]);
    block.cubeIndex = static_cast<f32>(cubeIndex);
    BindUniforms(holder, program, 1, &block, sizeof block);
    for (u32 level = firstLevel; level < std::min(levels, levelEnd); level++) {
        targets.Draw(holder, level);
        const f32 source[4] = {static_cast<f32>(static_cast<s32>(level) - 1)};
        BindUniforms(holder, program, 0, source, sizeof source);
        DrawRectangle(holder);
        record::PopTarget(holder);
        targets.Wait(holder);
    }
    cube.desc.minLod = oldDesc.minLod;
    cube.desc.maxLod = oldDesc.maxLod;
    cube.desc.lodBias = oldDesc.lodBias;
    change(8);
    cube.desc.magFilter = oldDesc.magFilter;
    cube.desc.minFilter = oldDesc.minFilter;
    cube.desc.mipFilter = oldDesc.mipFilter;
    change(4);
}

void CubeFilter::MakeLevels(const CubeFilterJob& job) const {
    const bool isOneCube = job.pTexture->shape.depth == kFaceCount;
    MakeCubeLevels(*job.pHolder, *job.pTexture, isOneCube ? 0 : job.cubeIndex, 1, 0xffffffffu);
}

void CubeFilter::Blur(const CubeFilterJob& job) const {
    constexpr usize kVirtual_Apply = 0;
    constexpr usize kVirtual_IsOn = 1;
    DrawHolder& holder = *job.pHolder;
    TextureSamplerData& cube = *job.pTexture;
    DrawState state;
    record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    record::Apply(holder, state);
    FaceTargets targets(cube, job.cubeIndex);

    const ShaderProgram& program = GetProgram(kProgram_Blur, cube, true);
    record::BindProgram(holder, program);
    const u32 levels = std::min<u32>(cube.shape.levels, levelCount);
    for (u32 level = 1; level < levels; level++) {
        const s32 asked = static_cast<s32>(level == 1 ? firstSampleCount : sampleCount);
        const u32 count = static_cast<u32>(std::clamp<s32>(asked, 1, static_cast<s32>(kMaxSamples)));
        record::BindTexture(holder, program, 0, reinterpret_cast<TextureSampler&>(cube));
        f32 roughness = std::min(static_cast<f32>(level) / static_cast<f32>(levels - 1), 1.0f);
        if (engine::CallVirtual<bool>("cube_filter_curve_is_on", kVirtual_IsOn, &curve)) {
            engine::CallVirtual<void>("cube_filter_curve", kVirtual_Apply, &curve, static_cast<f32>(roughness), &roughness);
        }
        SamplesBlock samples;
        MakeSamples(samples, roughness, count, std::max<u32>(cube.shape.width, 1));
        BindUniforms(holder, program, 1, &samples, sizeof samples);
        BlurBlock block;
        block.sampleCount = static_cast<f32>(count);
        block.cubeIndex = static_cast<f32>(static_cast<s32>(job.cubeIndex));
        std::copy(&kFaceAxes[0][0], &kFaceAxes[0][0] + kFaceCount * 12, &block.axes[0][0]);
        BindUniforms(holder, program, 0, &block, sizeof block);
        targets.Draw(holder, level);
        DrawRectangle(holder);
        record::PopTarget(holder);
    }
    targets.Wait(holder);
}

}  // namespace agl::env
