#include "gsys/gsys_ScreenSpaceOcclusion.h"
#include "agl/agl_OcclusionDepth.h"
#include "nn/util/util_MinMax.h"

#include <iterator>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_TextureLevels.h"
#include "agl/agl_UniformRing.h"
#include "agl/agl_ViewCamera.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/util/util_Math.h"

namespace gsys {

namespace {

using agl::record::ShownTexture;
using engine::TexturePlace;

constexpr u32 kTextureOption = 2;      // (DynamicTextureDesc::unk30, meaning unknown)
constexpr u32 kTextureOptionOld = 1;   // (DynamicTextureDesc::unk28, meaning unknown)
constexpr u8 kNearest = 0;
constexpr u8 kLinear = 1;
constexpr u8 kMip_None = 0;
constexpr u8 kMip_Nearest = 1;
constexpr u8 kMip_Linear = 2;
constexpr u32 kUsedTarget0 = 1;
constexpr u32 kDirty_Filter = 1u << 2;
constexpr u32 kDirty_Lod = 1u << 3;

/// The bell blur's block
struct BellBlurValues {
    static constexpr u32 WeightCount = 8;

    /// A weight, at the start of an element of the array. The first element has more
    struct Element {
        f32 weight = 0.0f;
        f32 unk04 = 0.0f;
        f32 invSize[2] = {};
    };
    Element elements[WeightCount] = {};
    s32 count = 0;   // +0x80
    u32 unk84[3] = {};

    void SetWeights(u32 weightCount);
};
static_assert(sizeof(BellBlurValues) == 0x90);

/// A bell curve over the pixel and those beside it. The outer weights are raised, the middle one is not
void BellBlurValues::SetWeights(u32 weightCount) {
    constexpr f32 kRaise = 0.3f;
    if (weightCount == 0) return;
    const f32 half = (static_cast<f32>(weightCount) * 2.0f - 2.0f) * 0.25f;
    const f32 width = half + half;
    const f32 middle = nn::util::math::exp(-0.0f / width);
    f32 sum = middle + 0.0f;
    f32 curve[WeightCount] = {};
    const u32 count = nn::util::Min(weightCount, WeightCount);   // (more: the engine writes past its own array)
    for (u32 i = 1; i < count; ++i) {
        curve[i] = nn::util::math::exp(-static_cast<f32>(i * i) / width);
        sum = curve[i] * 2.0f + sum;
    }
    const f32 scale = 1.0f / sum;
    elements[0].weight = middle * scale;
    for (u32 i = 1; i < count; ++i) elements[i].weight = scale * curve[i] + kRaise;
}

/// The turn of the samples' spiral
f32 GetSpiralAngle(s32 sampleCount) {
    constexpr f32 kTurn = 6.28f;
    constexpr f32 kTurns[] = {3.0f, 3.0f, 5.0f, 5.0f, 9.0f, 7.0f, 9.0f, 7.0f, 7.0f, 7.0f, 7.0f, 7.0f, 9.0f, 5.0f, 5.0f, 5.0f};   // for 1 to 16 samples
    constexpr f32 kOtherTurns = 7.0f;
    const u32 spiral = static_cast<u32>(sampleCount) - 1u;
    return (spiral < std::size(kTurns) ? kTurns[spiral] : kOtherTurns) * kTurn;
}

u32 GetShownWidth(const ShownTexture& texture) { return nn::util::Max<u32>(texture.shape.width, 1); }
u32 GetShownHeight(const ShownTexture& texture) {
    return texture.shape.type == agl::DynamicTextureShape::Type_1dArray ? texture.shape.height : nn::util::Max<u32>(texture.shape.height, 1);
}

agl::DynamicTextureDesc MakeDesc(const char* pName, agl::TextureFormat format, u32 width, u32 height) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = width;
    desc.height = height;
    return desc;
}

void SetFilter(agl::TextureSamplerData& sampler, u8 filter, u8 mipFilter) {
    sampler.desc.magFilter = sampler.desc.minFilter = filter;
    sampler.desc.mipFilter = mipFilter;
    sampler.dirty |= kDirty_Filter;
}

struct Lods {
    f32 min = 0.0f;
    f32 max = 0.0f;
    f32 bias = 0.0f;
};

void SetLods(agl::TextureSamplerData& sampler, const Lods& lods) {
    sampler.desc.minLod = lods.min;
    sampler.desc.maxLod = lods.max;
    sampler.desc.lodBias = lods.bias;
    sampler.dirty |= kDirty_Lod;
}

Lods GetLods(const agl::TextureSamplerData& sampler) { return {sampler.desc.minLod, sampler.desc.maxLod, sampler.desc.lodBias}; }

agl::TextureSampler& AsSampler(agl::TextureSamplerData& sampler) { return sampler; }

void SetSize(agl::RenderBuffer& buffer, f32 width, f32 height) {
    buffer.SetVirtualSize(width, height);
    buffer.SetPhysicalArea(0.0f, 0.0f, width, height);
}

/// No depth test, no blending, two color channels
void InitializeState(agl::DrawState& state) {
    constexpr u32 kChannelsOfTarget0 = 0xf;
    constexpr u32 kRedGreen = 3;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask = (state.colorMask & ~kChannelsOfTarget0) | kRedGreen;
}

}  // namespace

void SsOcclusionCamera::Set(const agl::ViewCamera& camera) {
    constexpr f32 kPerspective = -0.5f;   // (m[3][2] is -1 or 0)
    const nn::util::MatrixRowMajor4x4f& projection = camera.frustum.projection;
    const f32 scale = projection.m[2][2];
    const f32 offset = projection.m[2][3];
    const bool isProjective = projection.m[3][2] < kPerspective;
    f32 ends[2];   // the distances at the depth's two ends
    if (agl::GetGraphicsDepthMode() == sead::DepthMode::kZeroToOne) {
        if (isProjective) {
            const f32 ratio = offset / scale;
            ends[0] = ratio;
            ends[1] = scale * ratio / (scale + 1.0f);
        } else {
            const f32 invScale = 1.0f / scale;
            ends[0] = offset * invScale;
            ends[1] = ends[0] - invScale;
        }
    } else if (isProjective) {
        const f32 invOffset = -1.0f / offset;
        const f32 ratio = scale / offset;
        ends[0] = 1.0f / (invOffset + ratio);
        ends[1] = 1.0f / (ratio - invOffset);
    } else {
        const f32 range = -2.0f / scale;
        const f32 shift = -(range * offset);
        ends[0] = (shift - range) * 0.5f;
        ends[1] = (range + shift) * 0.5f;
    }
    const bool isReversed = (isProjective ? offset : scale) > 0.0f;
    nearDistance = isReversed ? ends[1] : ends[0];
    farDistance = isReversed ? ends[0] : ends[1];
    tangent = 1.0f / projection.m[1][1];
    aspect = projection.m[1][1] / projection.m[0][0];
    isPerspective = NN_UTIL_HAS_ANY(camera.frustum.flags, sead::FrustumFlag::Perspective);
}

f32 SsOcclusionCamera::CalcDepth(f32 distance, bool isReversed) const {
    const f32 zero = isReversed ? farDistance : nearDistance;
    const f32 one = isReversed ? nearDistance : farDistance;
    const sead::DepthMode mode = agl::GetGraphicsDepthMode();
    const f32 range = one - zero;
    if (!isPerspective) {
        const f32 ratio = (distance - zero) / range;
        if (mode == sead::DepthMode::kMinusOneToOne) return nn::util::math::fma(ratio, 2.0f, -1.0f);
        return mode == sead::DepthMode::kZeroToOne ? ratio : 0.0f;
    }
    if (mode == sead::DepthMode::kMinusOneToOne) {
        return nn::util::math::fma(distance, nearDistance + farDistance, -(one * (zero + zero))) / (distance * range);
    }
    return mode == sead::DepthMode::kZeroToOne ? one * (distance - zero) / (distance * range) : 0.0f;
}

/// A view's draw
class ScreenSpaceOcclusion::Recorder {
public:
    Recorder(ScreenSpaceOcclusion& newOcclusion, agl::DrawHolder& newHolder, const DrawArg& newArg)
        : occlusion(newOcclusion), holder(newHolder), arg(newArg), view(newOcclusion.GetView(newArg.viewIndex)),
          width(static_cast<f32>(newArg.width)), height(static_cast<f32>(newArg.height)) {}

    void Run();

private:
    const ShownTexture& GetTexture(const void* pTexture) const { return *static_cast<const agl::DynamicTexture*>(pTexture); }
    bool IsBellBlur() const {
        const bool searches = occlusion.ssaoType.ref() == Method_Alchemy || occlusion.ssaoType.ref() == Method_Scalable;
        return searches && occlusion.alchemyBlurType.ref() == BlurKind_Bell;
    }
    s32 GetLevelCount() const { return occlusion.mipBlurNum.ref() != 0 ? 2 : 1; }

    void Allocate(void*& pTexture, const agl::DynamicTextureDesc& desc, TexturePlace place) {
        agl::record::FreeTexture(pTexture);
        pTexture = &agl::record::AllocateTexture(holder, desc, place);
    }
    void Set(const agl::ShaderProgram& program, agl::ProgramConstant constant, const f32 (&values)[4]) {
        agl::record::SetConstant(holder, program, constant, values);
    }
    void BindTexture(const agl::ShaderProgram& program, u32 slot, agl::TextureSamplerData& sampler) {
        agl::record::BindTexture(program, holder, slot, AsSampler(sampler));
    }
    /// (the vertices are bound already)
    void DrawQuad() {
        const auto& quad = agl::record::GetShapeMeshes().screenQuad.triangles;
        agl::record::DrawIndices(quad, holder, quad.primitive, 1);
    }
    void BindQuad() {
        agl::record::BindVertexStates(agl::record::GetShapeVertexArrays().screenQuad, holder);
        agl::record::BindVertexBuffers(agl::record::GetShapeVertexArrays().screenQuad, holder);
    }
    void WaitForTarget() {
        agl::record::Barrier(view.target.texture, holder, {2});
    }
    void EndAndWait() {
        agl::record::PopTarget(holder);
        WaitForTarget();
    }
    void ShowInTarget(const void* pTexture) { view.target.Show(GetTexture(pTexture), view.target.level, view.target.layer); }

    void AllocateTextures();
    void ShowDepth();
    void MakeOwnDepthLevels();
    void ReduceDepth();
    void DrawMask();
    void BeginSearch();
    void FillBehind();
    void SearchWithLevels();
    void Search();
    void DrawVolume();
    void SetSearchConstants(const agl::ShaderProgram& program);
    void BlurBell();
    void BlurBellOnce(const agl::ShaderProgram& program, const agl::UniformBlock& block, const void* pFrom, const void* pTo);
    void BlurRepeatedly();
    void BlurOnce(const agl::ShaderProgram& program);
    void BeginHalfSize();
    void EndHalfSize();
    void CopySearched();

    ScreenSpaceOcclusion& occlusion;
    agl::DrawHolder& holder;
    const DrawArg& arg;
    ScreenSpaceOcclusionRecord& view;
    f32 width;
    f32 height;
    agl::DrawState state;
    bool hasDepthTarget = false;
    f32 blurSize[4] = {};   // 1 / width, 1 / height, height / width, 1
};

void ScreenSpaceOcclusion::Recorder::AllocateTextures() {
    SetFilter(view.sampler, kLinear, kMip_None);
    SetSize(view.buffer, width, height);
    agl::DynamicTextureDesc desc = MakeDesc("ao_buffer", agl::TextureFormat::R8_Unorm, arg.width, arg.height);
    desc.mipLevels = static_cast<u32>(GetLevelCount());
    desc.unk30 = kTextureOption;
    Allocate(view.pTexture, desc, TexturePlace::SsOcclusion);
    if (view.pSearched != nullptr) return;
    agl::DynamicTextureDesc searched =
        MakeDesc("ssao_ao", IsBellBlur() ? agl::TextureFormat::R16_G16_Float : agl::TextureFormat::R8_Unorm, arg.width, arg.height);
    searched.unk28 = kTextureOptionOld;
    view.pSearched = &agl::record::AllocateTexture(holder, searched, TexturePlace::SsOcclusionSearched);
}

void ScreenSpaceOcclusion::Recorder::ShowDepth() {
    view.reducedSampler.Show(*arg.pDepth);
    SetFilter(view.reducedSampler, kLinear, kMip_None);
    SetLods(view.reducedSampler, {0.0f, 1.0f});
}

void ScreenSpaceOcclusion::Recorder::MakeOwnDepthLevels() {
    constexpr s32 kReduce_Lowest = 2;   // (meaning a guess)
    if ((occlusion.scalableUseMipDepth.ref() & 1) == 0) return ShowDepth();
    const ShownTexture& depth = *arg.pDepth;
    agl::DynamicTextureDesc desc = MakeDesc("ssao_reduced_depth", depth.format, GetShownWidth(depth), GetShownHeight(depth));
    desc.mipLevels = static_cast<u32>(occlusion.scalableNumMipDepth.ref());
    desc.unk30 = kTextureOption;
    Allocate(view.pReducedDepth, desc, TexturePlace::SsOcclusionDepth);
    view.reducedSampler.Show(GetTexture(view.pReducedDepth));
    SetFilter(view.reducedSampler, kLinear, kMip_Linear);
    SetLods(view.reducedSampler, {0.0f, static_cast<f32>(occlusion.scalableNumMipDepth.ref() - 1)});
    const auto& copy = *static_cast<const agl::DynamicTexture*>(view.pReducedDepth);
    CopyTexture(holder, reinterpret_cast<const agl::DynamicTexture&>(depth), copy, 0, 0);
    agl::record::MakeTextureLevels(holder, copy, kReduce_Lowest);
}

void ScreenSpaceOcclusion::Recorder::ReduceDepth() {
    const ShownTexture& depth = *arg.pDepth;
    const bool hasMask = (occlusion.hasMask & 1) != 0;
    const s32 lowerLevels = nn::util::Max(occlusion.lowerLevels, occlusion.hasMask != 0 ? occlusion.maskLevels : 0);
    if (lowerLevels < 1 && !hasMask) return ShowDepth();

    u32 levelWidth = GetShownWidth(depth);
    u32 levelHeight = GetShownHeight(depth);
    agl::DynamicTextureDesc desc = MakeDesc("ssao_reduced_depth", depth.format, levelWidth, levelHeight);
    desc.mipLevels = static_cast<u32>(lowerLevels + 1);
    desc.unk28 = kTextureOptionOld;
    Allocate(view.pReducedDepth, desc, TexturePlace::SsOcclusionReducedDepth);
    const ShownTexture& reduced = GetTexture(view.pReducedDepth);
    const u32 levels = reduced.shape.levels;

    const agl::ShaderProgram& program = *agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::SsaoReduce).pDefault;
    agl::record::BindProgram(program, holder);
    view.reducedSampler.Show(reduced);
    SetFilter(view.reducedSampler, kLinear, kMip_Linear);
    Set(program, agl::SsaoConstant::AOParam2, {1.0f, 0.0f, 0.0f, 0.0f});
    for (u32 level = 0; level < levels; ++level) {
        const f32 from = static_cast<f32>(level);
        SetLods(view.reducedSampler, {from, from});
        view.reducedTarget.Show(reduced, level, view.reducedTarget.layer);
        SetSize(view.reducedBuffer, static_cast<f32>(levelWidth), static_cast<f32>(levelHeight));
        view.reducedBuffer.SetRenderTargetColor(0, reinterpret_cast<agl::RenderTargetColor*>(&view.reducedTarget));
        const agl::Viewport viewport = agl::record::MakeViewport(view.reducedBuffer);
        agl::record::BeginTargets(view.reducedBuffer, holder, kUsedTarget0);
        agl::record::SetViewport(viewport, holder, view.reducedBuffer);
        BindTexture(program, 0, level == 0 ? view.sampler : view.reducedSampler);
        DrawQuad();
        agl::record::PopTarget(holder);
        levelWidth >>= 1;
        levelHeight >>= 1;
    }
    SetLods(view.reducedSampler, {0.0f, static_cast<f32>(occlusion.lowerLevels + 1)});
    if (hasMask) DrawMask();
}

void ScreenSpaceOcclusion::Recorder::DrawMask() {
    const f32* pArea = view.reducedBuffer.GetPhysicalArea();   // (of the last level)
    const auto maskWidth = static_cast<u32>(static_cast<s32>(pArea[2] - pArea[0]));
    const auto maskHeight = static_cast<u32>(static_cast<s32>(pArea[3] - pArea[1]));
    agl::DynamicTextureDesc desc = MakeDesc("ssao_mask", agl::TextureFormat::R8_Unorm, maskWidth, maskHeight);
    desc.unk28 = kTextureOptionOld;
    Allocate(view.pMask, desc, TexturePlace::SsOcclusionMask);
    view.reducedTarget.Show(GetTexture(view.pMask), 0, 0);
    const agl::ShaderProgram& program = agl::record::GetSystemProgram(agl::SystemShaderProgram::SsaoMask);
    agl::record::BindProgram(program, holder);
    BindTexture(program, 0, view.reducedSampler);
    const agl::Viewport viewport = agl::record::MakeViewport(view.reducedBuffer);
    agl::record::BeginTargets(view.reducedBuffer, holder, kUsedTarget0);
    agl::record::SetViewport(viewport, holder, view.reducedBuffer);
    DrawQuad();
    agl::record::PopTarget(holder);
    view.maskSampler.Show(GetTexture(view.pMask));
}

void ScreenSpaceOcclusion::Recorder::BeginSearch() {
    ShowInTarget(view.pSearched);
    agl::record::SetViewport(agl::record::MakeViewport(view.buffer), holder, view.buffer);
    const auto* pDepth = reinterpret_cast<const agl::TargetData*>(view.pDepthTarget);
    hasDepthTarget = pDepth != nullptr && arg.width == GetShownWidth(pDepth->texture) && arg.height == GetShownHeight(pDepth->texture);
    if (hasDepthTarget) {
        FillBehind();
    } else {
        view.buffer.SetRenderTargetDepth(nullptr);
        agl::record::BeginTargets(view.buffer, holder, kUsedTarget0);
    }
    agl::record::Apply(state, holder);
}

/// White where the scene is behind the distance the occlusion ends at. The search then takes the other pixels only
void ScreenSpaceOcclusion::Recorder::FillBehind() {
    const bool isReversed = view.isDepthReversed == 1;
    state.depthTest = 1;
    state.depthWrite = 0;
    state.depthFunc = static_cast<u8>(isReversed ? nn::gfx::DepthFunc::Gequal : nn::gfx::DepthFunc::Lequal);
    agl::record::Apply(state, holder);
    view.buffer.SetRenderTargetDepth(view.pDepthTarget);
    agl::record::BeginTargets(view.buffer, holder, kUsedTarget0);
    const agl::ShaderProgram& program = agl::record::GetSystemProgram(agl::SystemShaderProgram::ClearQuad);
    agl::record::BindProgram(program, holder);
    const f32 depth = arg.camera.CalcDepth(occlusion.aoFar.ref(), view.isDepthReversed != 0);
    agl::record::SetConstant(holder, program, agl::TextureConstant::QuadTriangleZ, depth);
    Set(program, agl::TextureConstant::Color, {1.0f, 1.0f, 1.0f, 1.0f});
    DrawQuad();
    state.depthFunc = static_cast<u8>(isReversed ? nn::gfx::DepthFunc::Less : nn::gfx::DepthFunc::Greater);
}

/// What both searches are told first (AlchemyAoBuffer's list is ScalableAoBuffer's first six)
void ScreenSpaceOcclusion::Recorder::SetSearchConstants(const agl::ShaderProgram& program) {
    const SsOcclusionCamera& camera = arg.camera;
    f32 depth = view.isDepthReversed == 0 ? 1.0f : 0.0f;
    if (hasDepthTarget) depth = camera.CalcDepth(occlusion.aoFar.ref(), view.isDepthReversed != 0);
    const f32 range = camera.farDistance - camera.nearDistance;
    const f32 scaleY = camera.isPerspective ? camera.farDistance * camera.tangent : camera.tangent;
    const f32 scaleX = camera.aspect * scaleY;
    const f32 radius = occlusion.alchemyRadius.ref();
    Set(program, agl::ScalableAoBufferConstant::CameraParam, {camera.nearDistance, camera.farDistance, range, camera.aspect});
    Set(program, agl::ScalableAoBufferConstant::FrustumCorner, {scaleX, scaleY, camera.nearDistance / camera.farDistance, range / camera.farDistance});
    Set(program, agl::ScalableAoBufferConstant::FrustumCorner2, {scaleX + scaleX, scaleY + scaleY, depth, 0.0f});
    Set(program, agl::ScalableAoBufferConstant::TextureSize, {width, height, 1.0f / width, 1.0f / height});
    Set(program, agl::ScalableAoBufferConstant::Param0,
        {radius, radius * radius, occlusion.alchemyBias.ref(), occlusion.alchemyDensity.ref()});
    const bool hasLevels = occlusion.ssaoType.ref() == Method_Scalable;
    Set(program, agl::ScalableAoBufferConstant::Param1,
        {occlusion.alchemyMaxRadius.ref(), occlusion.alchemyDetectionIntensity.ref(), 1.0f / (radius * radius),
                     hasLevels ? static_cast<f32>(occlusion.scalableMipBias.ref()) : 0.0f});
}

void ScreenSpaceOcclusion::Recorder::SearchWithLevels() {
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::ScalableAoBuffer);
    const u32 variation = occlusion.scalableUseMipDepth.ref() * variations.GetOptionStride(0) +
                          occlusion.scalableUseFalloff.ref() * variations.GetOptionStride(1) +
                          (arg.camera.isPerspective ? variations.GetOptionStride(2) : 0u);
    const agl::ShaderProgram& program = *variations.GetVariation(variation);
    agl::record::BindProgram(program, holder);
    BindTexture(program, 0, view.reducedSampler);
    SetSearchConstants(program);
    const s32 count = occlusion.alchemySamplePairNum.ref();
    Set(program, agl::ScalableAoBufferConstant::Param2, {static_cast<f32>(count), 1.0f / static_cast<f32>(count), GetSpiralAngle(count),
                     static_cast<f32>(static_cast<u32>(occlusion.scalableNumMipDepth.ref() - 1))});
    Set(program, agl::ScalableAoBufferConstant::Param3, {occlusion.scalablePowerExponent.ref(), 0.0f, 0.0f, 0.0f});
    DrawQuad();
}

void ScreenSpaceOcclusion::Recorder::Search() {
    constexpr s32 kMaxCount = 16;
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::AlchemyAoBuffer);
    const s32 count = nn::util::Clamp(occlusion.alchemySamplePairNum.ref(), 1, kMaxCount);
    const u32 variation = (arg.camera.isPerspective ? variations.GetOptionStride(1) : 0u) +
                          static_cast<u32>(count - 1) * variations.GetOptionStride(0);
    const agl::ShaderProgram& program = *variations.GetVariation(variation);
    agl::record::BindProgram(program, holder);
    BindTexture(program, 0, view.reducedSampler);
    SetSearchConstants(program);
    DrawQuad();
}

void ScreenSpaceOcclusion::Recorder::DrawVolume() {
    constexpr s32 kPerCount = 4;
    const SsOcclusionCamera& camera = arg.camera;
    const s32 options = (occlusion.hasMask << 1 | occlusion.samplePairNum.ref() << 2 | (camera.isPerspective ? 1 : 0))
        - kPerCount;
    const agl::ShaderProgram& program = *agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::SsaoAoBuffer).GetVariation(static_cast<u32>(nn::util::Max(options, 0)));
    agl::record::BindProgram(program, holder);
    BindTexture(program, 2, view.reducedSampler);
    BindTexture(program, 0, view.sampler);
    BindTexture(program, 1, occlusion.unk358);
    if (occlusion.hasMask == 1) BindTexture(program, 3, view.maskSampler);

    const s32 count = nn::util::Clamp(occlusion.samplePairNum.ref(), 1, MaxSamples);
    for (s32 i = 0; i < count; ++i) occlusion.samples[i].scale = 1.0f / (occlusion.sampleSizes[i] * 0.5f);
    f32 depth = view.isDepthReversed == 0 ? 1.0f : 0.0f;
    if (hasDepthTarget) depth = camera.CalcDepth(occlusion.aoFar.ref(), view.isDepthReversed != 0);
    const f32 range = camera.farDistance - camera.nearDistance;
    const f32 twice = occlusion.density.ref() + occlusion.density.ref();
    Set(program, agl::SsaoConstant::AOParam0,
        {occlusion.radius.ref(), occlusion.variableDistMin.ref(), range / occlusion.distAttn.ref(),
         occlusion.unk1D0 * 0.5f});
    Set(program, agl::SsaoConstant::AOParam1, {0.0f, twice, 1.0f - occlusion.depthOffset.ref(), 1.0f / camera.tangent});
    Set(program, agl::SsaoConstant::AOParam2, {depth, 1.0f / static_cast<f32>(GetShownHeight(view.sampler)), height, 0.0f});
    Set(program, agl::SsaoConstant::NearFar, {camera.nearDistance, camera.farDistance, range, camera.farDistance});
    Set(program, agl::SsaoConstant::InvTexSize, {1.0f / width, 1.0f / height, height / width, 0.25f});
    agl::record::SetConstantArray(holder, program, agl::SsaoConstant::SamplePoint,
                                  nn::util::ArrayView<const Sample>(occlusion.samples, static_cast<usize>(count)));
    DrawQuad();
}

void ScreenSpaceOcclusion::Recorder::BlurBell() {
    SetFilter(view.sampler, kNearest, kMip_Nearest);
    BellBlurValues values;
    values.count = occlusion.alchemyBilateralBlurKernel.ref() + 2;
    values.SetWeights(static_cast<u32>(values.count));
    values.elements[0].unk04 = occlusion.alchemyBilateralDepthThreshold.ref();
    values.elements[0].invSize[0] = 1.0f / width;
    values.elements[0].invSize[1] = 1.0f / height;
    const agl::UniformBlock& block = agl::GetUniformRing().Allocate(&values, sizeof values);

    agl::DynamicTextureDesc desc = MakeDesc("bilateral(tmp)", agl::TextureFormat::R16_G16_Float, arg.width, arg.height);
    desc.unk30 = kTextureOption;
    void* pTemporary = &agl::record::AllocateTexture(holder, desc, TexturePlace::SsOcclusionBell);
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::SsaoBilateral);
    BlurBellOnce(*variations.pDefault, block, view.pSearched, pTemporary);
    BlurBellOnce(*variations.pPrograms, block, pTemporary, view.pTexture);
    agl::record::FreeTexture(pTemporary);
    view.sampler.Show(GetTexture(view.pTexture));
    SetFilter(view.sampler, kLinear, kMip_Nearest);
}

void ScreenSpaceOcclusion::Recorder::BlurBellOnce(const agl::ShaderProgram& program, const agl::UniformBlock& block, const void* pFrom,
                                                  const void* pTo) {
    agl::record::BindProgram(program, holder);
    view.sampler.Show(GetTexture(pFrom));
    ShowInTarget(pTo);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetUniformBlockLocation(0), 0);
    BindTexture(program, 0, view.sampler);
    const agl::Viewport viewport = agl::record::MakeViewport(view.buffer);
    agl::record::BeginTargets(view.buffer, holder, kUsedTarget0);
    agl::record::SetViewport(viewport, holder, view.buffer);
    DrawQuad();
    EndAndWait();
}

/// Into a texture in between and back, again and again
void ScreenSpaceOcclusion::Recorder::BlurRepeatedly() {
    SetFilter(view.sampler, kLinear, kMip_Nearest);
    view.sampler.Show(GetTexture(view.pSearched));
    if (view.pGuide != nullptr) view.guideSampler.Show(*view.pGuide);
    InitializeState(state);
    agl::record::Apply(state, holder);
    const s32 count = occlusion.blurNum.ref() + occlusion.mipBlurNum.ref();
    if (count < 1) return CopySearched();

    agl::DynamicTextureDesc desc = MakeDesc("ssao_blur_temp", GetTexture(view.pTexture).format, arg.width, arg.height);
    desc.mipLevels = static_cast<u32>(GetLevelCount());
    void* pTemporary = &agl::record::AllocateTexture(holder, desc, TexturePlace::SsOcclusionBlur);
    blurSize[0] = 1.0f / width;
    blurSize[1] = 1.0f / height;
    blurSize[2] = height / width;
    blurSize[3] = 1.0f;
    const Lods lods = GetLods(view.sampler);
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::SsaoBlur);
    for (s32 i = 0; i < count; ++i) {
        if (i == occlusion.blurNum.ref()) BeginHalfSize();
        const u32 guide = view.pGuide != nullptr ? variations.GetOptionStride(1) : 0u;

        ShowInTarget(pTemporary);
        const agl::Viewport viewport = agl::record::MakeViewport(view.buffer);
        agl::record::BeginTargets(view.buffer, holder, kUsedTarget0);
        agl::record::SetViewport(viewport, holder, view.buffer);
        BlurOnce(*variations.GetVariation(guide));

        ShowInTarget(view.pTexture);
        agl::record::BeginTargets(view.buffer, holder, kUsedTarget0);
        view.sampler.Show(GetTexture(pTemporary));
        BlurOnce(*variations.GetVariation(guide + variations.GetOptionStride(0)));
        view.sampler.Show(GetTexture(view.pTexture));
    }
    if (occlusion.mipBlurNum.ref() != 0) {
        EndHalfSize();
        SetLods(view.sampler, lods);
        SetFilter(view.sampler, kLinear, kMip_Linear);
    }
    agl::record::FreeTexture(pTemporary);
}

void ScreenSpaceOcclusion::Recorder::BlurOnce(const agl::ShaderProgram& program) {
    agl::record::BindProgram(program, holder);
    const f32 twice = occlusion.density.ref() + occlusion.density.ref();
    Set(program, agl::SsaoConstant::AOParam1, {0.0f, twice, 1.0f - occlusion.depthOffset.ref(), 0.0f});
    Set(program, agl::SsaoConstant::AOParam2, {0.0f, 0.0f, 0.0f, 0.0f});
    Set(program, agl::SsaoConstant::InvTexSize, blurSize);
    BindTexture(program, 0, view.sampler);
    BindTexture(program, 3, view.guideSampler);
    DrawQuad();
    EndAndWait();
}

/// The result's second level from its first
void ScreenSpaceOcclusion::Recorder::BeginHalfSize() {
    constexpr u32 kHalf = 1;
    WaitForTarget();
    SetLods(view.sampler, {});
    const ShownTexture& result = GetTexture(view.pTexture);
    view.target.Show(result, kHalf, view.target.layer);
    const u32 leastHeight = result.shape.type == agl::DynamicTextureShape::Type_1dArray ? result.shape.height : 1u;
    const f32 halfWidth = static_cast<f32>(nn::util::Max<u32>(result.shape.width >> kHalf, 1));
    const f32 halfHeight = static_cast<f32>(nn::util::Max<u32>(result.shape.height >> kHalf, leastHeight));
    SetSize(view.buffer, halfWidth, halfHeight);
    const agl::Viewport viewport = agl::record::MakeViewport(view.buffer);
    agl::record::BeginTargets(view.buffer, holder, kUsedTarget0);
    agl::record::SetViewport(viewport, holder, view.buffer);
    blurSize[0] = 1.0f / halfWidth;
    blurSize[1] = 1.0f / halfHeight;
    blurSize[2] = halfHeight / halfWidth;
    blurSize[3] = 1.0f;
    DrawFullTexture(holder, view.sampler, {});
    SetLods(view.sampler, {1.0f, 1.0f});
    EndAndWait();
    BindQuad();
    if (occlusion.blurNum.ref() == 0) view.sampler.Show(result);
}

void ScreenSpaceOcclusion::Recorder::EndHalfSize() {
    const ShownTexture& result = GetTexture(view.pTexture);
    if (view.target.level != 0) {
        view.target.dirty |= agl::TargetData::Dirty_Level;
        view.target.level = 0;
    }
    SetSize(view.buffer, static_cast<f32>(GetShownWidth(result)), static_cast<f32>(GetShownHeight(result)));
}

/// No blur: the result is what the search made
void ScreenSpaceOcclusion::Recorder::CopySearched() {
    ShowInTarget(view.pTexture);
    const agl::Viewport viewport = agl::record::MakeViewport(view.buffer);
    agl::record::BeginTargets(view.buffer, holder, kUsedTarget0);
    agl::record::SetViewport(viewport, holder, view.buffer);
    agl::record::TextureDraw draw;
    draw.pSampler = &view.sampler;
    draw.pViewport = &viewport;
    draw.pScale = engine::pUnitScale;      // 1, 1
    draw.pPosition = engine::pZeroPosition;   // 0, 0
    agl::record::CopyTexture(holder, draw);
    EndAndWait();
    view.sampler.Show(GetTexture(view.pTexture));
}

void ScreenSpaceOcclusion::Recorder::Run() {
    InitializeState(state);
    agl::record::Apply(state, holder);
    AllocateTextures();
    BindQuad();
    view.sampler.Show(*arg.pDepth);
    SetFilter(view.sampler, kNearest, kMip_None);
    const s32 method = occlusion.ssaoType.ref();
    if (method == Method_Scalable) {
        MakeOwnDepthLevels();
    } else {
        ReduceDepth();
    }
    BeginSearch();
    switch (method) {
        case Method_Scalable: SearchWithLevels(); break;
        case Method_Alchemy: Search(); break;
        case Method_Volume: DrawVolume(); break;
        default: break;
    }
    EndAndWait();
    view.buffer.SetRenderTargetDepth(nullptr);
    agl::record::FreeTexture(view.pReducedDepth);
    if (IsBellBlur()) {
        BlurBell();
    } else {
        BlurRepeatedly();
    }
    agl::record::FreeTexture(view.pMask);
    agl::record::FreeTexture(view.pSearched);
}

void ScreenSpaceOcclusion::Draw(agl::DrawHolder& holder, const DrawArg& arg) { Recorder(*this, holder, arg).Run(); }

void DrawSsOcclusion(agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config, SunShadowModule& shadow) {
    constexpr u8 kIsShown = 1;
    constexpr s32 kSlot = 16;
    const DepthShadowParam& param = *shadow.pParam;
    if (param.createSsOcclusion != 1 || param.freeSsOcclusion != 1 || shadow.pSsOcclusion == nullptr) return;
    RenderPassConfigEntry& entry = config.GetEntry(view.viewSlot);
    const bool isFull = param.ssOcclusionFullDepth != 0;
    if ((entry.flags8 & (isFull ? RenderPassConfigEntry::Flag8_Full : RenderPassConfigEntry::Flag8_ReducedDepth)) == 0) return;

    agl::DepthBufferEx& depthBuffer = entry.depthBuffer;
    const agl::TextureData& depth = isFull ? depthBuffer.textureB[0] : depthBuffer.reducedTextureB[0];
    ScreenSpaceOcclusion& occlusion = *shadow.pSsOcclusion;
    const agl::ViewCamera& camera = *view.pCameras;
    ScreenSpaceOcclusionRecord& record = occlusion.GetView(view.viewSlot);
    record.pDepthTarget = &(isFull ? depthBuffer.textureC : depthBuffer.reducedTextureC);
    record.isDepthReversed = NN_UTIL_HAS_ANY(camera.flags, agl::ViewCameraFlag::ProjectionSign) ? 1 : 0;
    record.pGivenBuffer = nullptr;
    const bool hasGuide = (entry.flags8 & RenderPassConfigEntry::Flag8_OcclusionGuide) != 0;
    record.pGuide = hasGuide ? &depthBuffer.unk1f68 : nullptr;
    if (occlusion.isEnable.ref() == 0) return;

    ScreenSpaceOcclusion::DrawArg arg;
    arg.camera.Set(camera);
    arg.viewIndex = view.viewSlot;
    arg.width = nn::util::Max<u32>(depth.shape.width, 1);
    arg.height = nn::util::Max<u32>(depth.shape.height, 1);
    arg.pDepth = &depth;
    occlusion.Draw(holder, arg);
    if (occlusion.isEnable.ref() != kIsShown || (view.viewFlags & RmViewRecord::ViewFlag_KeepTextures) != 0) return;
    view.pTextures[kSlot] = &record.sampler;
    view.textureStates[kSlot].flags = view.textureStates[kSlot].flags & ~RmViewTextureStateFlag::Stale;
}

}  // namespace gsys
