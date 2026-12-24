#include "gsys/gsys_VolumeMask.h"

#include <cstring>

#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "nn/gfx/gfx_Enum.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_Env.h"

namespace gsys {

namespace {

/// The camera of a view (its first part)
struct Camera {
    u8 reserved000[0x108] = {};
    nn::util::MatrixRowMajor4x3f viewMatrix{};     // +0x108
    u8 reserved138[0x1a8 - 0x138] = {};
    nn::util::MatrixRowMajor4x4f projection{};     // +0x1a8
    u8 reserved1e8[0x228 - 0x1e8] = {};
    f32 nearDistance = 0.0f;                       // +0x228
    f32 farDistance = 0.0f;                        // +0x22c
};
static_assert(NN_OFFSETOF(Camera, viewMatrix) == 0x108);
static_assert(NN_OFFSETOF(Camera, projection) == 0x1a8);
static_assert(NN_OFFSETOF(Camera, nearDistance) == 0x228);

void SetShadow(VolumeMaskView& mask, SunShadow& shadow) {
    const s32 used = shadow.cascadeCount;
    SunShadowTarget& target = shadow.target;
    mask.cascadeCount = used;
    mask.pShadowTexture = static_cast<agl::TextureSamplerData*>(target.pSampledView);
    if ((target.thirdTextureBound & 1) != 0) {
        mask.cascadeCount = nn::util::Max(target.cascadeCountThird, used);
        mask.pShadowTexture = &target.quarterDepthView;
    } else if (target.secondTextureBound == 1) {
        mask.cascadeCount = nn::util::Max(target.cascadeCountCopy, used);
        mask.pShadowTexture = &target.halfDepthView;
    }
    for (s32 i = 0; i < VolumeMaskView::MaxCascades; ++i) {
        mask.distances[i] = i < used && i < mask.cascadeCount ? shadow.pCascadeNear[i] : 0.0f;
        if (i < used) mask.matrices[i] = shadow.GetRecord(i).texMatrix;
    }
}

/// What the steps pass on beginning their targets (libs' SetTargets reads only ClearDepthToZero of them)
namespace StepTargetFlag {
constexpr u32 Color0 = 1u << 0;
constexpr u32 Depth = 1u << 8;
}  // namespace StepTargetFlag

constexpr f32 kWholeScale[2] = {1.0f, 1.0f};
constexpr f32 kOrigin[2] = {0.0f, 0.0f};

/// The view's buffer begun with its viewport (draw_targets_begin, draw_viewport_scissor)
void BeginStep(VolumeMaskView& view, agl::DrawHolder& holder, u32 flags) {
    const agl::Viewport viewport = agl::record::MakeViewport(view.buffer);
    agl::record::BeginTargets(view.buffer, holder, &viewport, flags);
    agl::record::SetViewport(viewport, holder, view.buffer);
}

/// The view's buffer ended, and what was drawn into the target waited for
void EndStep(VolumeMaskView& view, agl::DrawHolder& holder, const agl::RenderTarget& target) {
    agl::record::PopTarget(view.buffer, holder);
    agl::record::Barrier(*target.GetTexture(), holder, {nn::gfx::BarrierBit_OrderFragments});
}

void DrawScreenQuad(agl::DrawHolder& holder) {
    const agl::IndexStream& mesh = agl::record::GetShapeMeshes().screenQuad.triangles;
    agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
}

/// The constants the layer program and the raymarch share: the view's, the layer's and the shadow's
/// (pShadowProjections: a matrix for each cascade, or the one without cascades)
void SetLayerConstants(const agl::ShaderProgram& program, agl::DrawHolder& holder, const VolumeMaskView& view, const VolumeMaskLayer& layer,
                       const agl::TextureSamplerData& shadow, const nn::util::MatrixRowMajor4x4f& viewProjection, bool isZReversed,
                       const nn::util::MatrixRowMajor4x4f* pShadowProjections) {
    const f32 farRange = 1.0f - view.nearDistance / view.farDistance;
    agl::record::SetConstantMatrix44(program, holder, agl::VolumeMaskConstant::ViewProjMtx, viewProjection);
    agl::record::SetConstantMatrix34(program, holder, agl::VolumeMaskConstant::ViewInvMtx, view.viewInverse);
    const f32 sliceStep = 1.0f / static_cast<f32>(static_cast<s32>(layer.sliceCount) - 1);
    agl::record::SetConstantVec4(program, holder, agl::VolumeMaskConstant::LayerRenderInfo, {sliceStep, view.nearDistance, layer.sliceExponent, farRange});
    const nn::util::Float2 zCoeff = isZReversed ? nn::util::Float2{view.nearDistance / view.farDistance, farRange} : nn::util::Float2{1.0f, -farRange};
    agl::record::SetConstantVec2(program, holder, agl::VolumeMaskConstant::ViewZReconstructCoeff, zCoeff);
    agl::record::SetConstantFloat(program, holder, agl::VolumeMaskConstant::LayerNum, static_cast<f32>(layer.sliceCount));
    const nn::util::Float2 sizeRcp = {1.0f / static_cast<f32>(shadow.GetWidth()), 1.0f / static_cast<f32>(shadow.GetHeight())};
    agl::record::SetConstantVec2(program, holder, agl::VolumeMaskConstant::SizeRcp, sizeRcp);
    agl::record::SetConstantVec2(program, holder, agl::VolumeMaskConstant::DepthShadowAmplifier,
                                 {layer.shadowAmplifierMax - layer.shadowAmplifierMin, layer.shadowAmplifierMin});
    const s32 cascadeParam[2] = {view.cascadeParamX, view.cascadeParamY};
    agl::record::SetConstant(holder, program, agl::VolumeMaskConstant::CascadeParam, cascadeParam);
    const u32 cascades = static_cast<u32>(view.cascadeCount);
    if (cascades == 0) {
        agl::record::SetConstantMatrix44(program, holder, agl::VolumeMaskConstant::DepthShadowProj, pShadowProjections[0]);
    } else {
        agl::record::SetConstantArray(holder, program, agl::VolumeMaskConstant::DepthShadowProj,
                                      nn::util::ArrayView<const nn::util::MatrixRowMajor4x4f>(pShadowProjections, cascades));
        // each distance a vec4's x; one alone only its word
        if (cascades == 1) {
            agl::record::SetConstantFloat(program, holder, agl::VolumeMaskConstant::DepthShadowLength, view.distances[0]);
        } else {
            nn::util::Float4 lengths[VolumeMaskView::MaxCascades] = {};
            for (u32 i = 0; i < cascades; ++i) lengths[i].x = view.distances[i];
            agl::record::SetConstantArray(holder, program, agl::VolumeMaskConstant::DepthShadowLength,
                                          nn::util::ArrayView<const nn::util::Float4>(lengths, cascades));
        }
    }
}

/// Where a layer's slices or march start (the view's near distance when the layer starts there and it is past 0)
f32 GetLayerStart(const VolumeMaskView& view, const VolumeMaskLayer& layer) {
    return layer.startsAtNear == 1 && view.nearDistance > 0.0f ? view.nearDistance : layer.startDistance;
}

/// The distance a layer's slices or march cover: from its start to its end, at least half its own range
f32 GetLayerRange(const VolumeMaskLayer& layer, f32 start) {
    const f32 fromStart = layer.endDistance - start;
    const f32 half = (layer.endDistance - layer.startDistance) * 0.5f;
    return fromStart > half ? fromStart : half;
}

/// What a slice or the march adds to its distance
constexpr f32 kDistanceBias = 0x1p-17f;

/// Clip space onto the texture: x, y and z from -1..1 to 0..1
constexpr nn::util::MatrixRowMajor4x4f kClipToTexture = {{
    {0.5f, 0.0f, 0.0f, 0.5f},
    {0.0f, 0.5f, 0.0f, 0.5f},
    {0.0f, 0.0f, 0.5f, 0.5f},
    {0.0f, 0.0f, 0.0f, 1.0f},
}};

const agl::TextureSamplerData& GetDepth(const RenderPassConfigEntry& entry) {
    if ((entry.flags8 & RenderPassConfigEntry::Flag8_QuarterDepth) != 0) return entry.depthBuffer.quarterLinearDepth;
    if ((entry.flags8 & RenderPassConfigEntry::Flag8_ReducedDepth) != 0) return entry.depthBuffer.reducedLinearDepth;
    return entry.depthBuffer.linearDepth;
}

}  // namespace

void DrawVolumeMask(const ViewItemRenderer& items, agl::DrawHolder& holder, RmViewRecord& view, RenderPassConfig& config,
                    SunShadowModule& shadows) {
    VolumeMask* pObject = items.pObject90;
    if (pObject == nullptr || items.pOptions->object90Free != 1 || pObject->isOn != 1) return;
    const u32 slot = view.viewSlot;
    RenderPassConfigEntry& entry = config.GetEntry(slot);
    VolumeMaskView& mask = pObject->GetView(slot);
    const agl::RenderTarget& target = *entry.targetBuffer.GetRenderTargetColor(0);
    mask.width = target.GetWidth();
    mask.height = target.GetHeight();
    const Camera& camera = *reinterpret_cast<const Camera* const&>(view.pCameras);
    SetVolumeMaskCamera(camera.nearDistance, camera.farDistance, pObject, slot, &camera.projection, &camera.viewMatrix);
    SetShadow(mask, shadows.pShadows[slot < shadows.shadowCount ? slot : 0u]);
    DrawVolumeMaskModels(pObject, holder, slot);
    pObject->Draw(holder, slot, GetDepth(entry));
}

void VolumeMask::Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureSamplerData& depth) {
    if (isOn != 1 || GetView(viewSlot).isOn != 1) return;
    AllocateTextures(holder, viewSlot);
    CopyDepth(holder, viewSlot, depth);
    ReduceShadow(holder, viewSlot);
    for (s32 i = 0; i < layerCount; ++i) {
        if (pLayers[i].isOn != 1) continue;
        if (raymarches == 1) {
            RaymarchLayer(holder, viewSlot, static_cast<u32>(i));
        } else {
            DrawLayer(holder, viewSlot, static_cast<u32>(i));
        }
        ResolveLayer(holder, viewSlot, static_cast<u32>(i));
    }
    // (the engine then formats each drawn layer's debug names, "%d : mask", "%d : raw" and "%d : depth", into a
    // buffer it drops)
    if ((isOn & 1) != 0 && GetView(viewSlot).isOn == 1 && (keepsTextures & 1) != 0) return;
    FreeTextures(viewSlot);
}

void VolumeMask::AllocateTextures(agl::DrawHolder& holder, u32 viewSlot) {
    VolumeMaskView& view = GetView(viewSlot);
    for (agl::GPUMemAddress& zcull : view.levelZcull) zcull = agl::GPUMemAddress();
    for (s32 i = 0; i < layerCount; ++i) {
        const VolumeMaskLayer& layer = pLayers[i];
        if (layer.isOn != 1) continue;
        const u32 index = static_cast<u32>(i);
        agl::DynamicTextureDesc desc;
        desc.pName = "volume mask - layer";
        desc.format = static_cast<agl::TextureFormat>(layerFormat);
        desc.width = nn::util::Max<u32>(view.width >> layer.level, 1);
        desc.height = nn::util::Max<u32>(view.height >> layer.level, 1);
        agl::DynamicTexture*& pTexture = view.GetLayerTexture(index);
        agl::record::FreeTexture(pTexture);
        pTexture = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::VolumeMaskLayer);
        view.GetLayerSampler(index).Show(*view.GetLayerTexture(index));

        agl::DynamicTexture*& pDepth = view.pLevelDepths[layer.level];
        if (pDepth != nullptr) continue;
        agl::GPUMemAddress& zcull = view.levelZcull[layer.level];
        desc.pName = "volume mask - depth";
        desc.format = agl::TextureFormat::D32_Float;
        desc.pExtra = raymarches != 0 ? nullptr : &zcull;
        pDepth = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::VolumeMaskDepth);
        if (raymarches == 1) {
            zcull.offset = 0;
            zcull.pPool = nullptr;
            zcull.pBlock = nullptr;
        }
    }
    if (shadowLevel == 0) return;

    const agl::TextureSamplerData& shadow = *view.pShadowTexture;
    agl::DynamicTextureDesc desc;
    desc.pName = "volume mask - shadow";
    desc.format = agl::TextureFormat::D32_Float;
    desc.type = view.cascadeCount != 0 ? agl::DynamicTextureShape::Type_2dArray : agl::DynamicTextureShape::Type_2d;
    desc.width = shadow.shape.GetLevelWidth(shadowLevel);
    desc.height = shadow.shape.GetLevelHeight(shadowLevel);
    desc.depth = static_cast<u32>(view.cascadeCount);
    agl::record::FreeTexture(view.pShadowCopy);
    view.pShadowCopy = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::VolumeMaskShadow);
    view.shadowSampler.Show(*view.pShadowCopy);
    view.shadowSampler.SetCompare(shadow.desc.compareFunc);
}

void VolumeMask::SetTargets(u32 viewSlot, const agl::TextureData* pColor, const agl::TextureData* pDepth,
                            const agl::GPUMemAddress& zcull, u32 depthLayer) {
    VolumeMaskView& view = GetView(viewSlot);
    for (s32 i = 0; i < agl::RenderBuffer::ColorTargetCount; ++i) view.buffer.SetRenderTargetColor(i, nullptr);
    view.buffer.SetRenderTargetDepth(nullptr);
    f32 width = 0.0f;
    f32 height = 0.0f;
    if (pColor != nullptr) {
        width = static_cast<f32>(pColor->GetWidth());
        height = static_cast<f32>(pColor->GetHeight());
        view.colorTarget.Show(*pColor, view.colorTarget.level, view.colorTarget.layer);
        view.buffer.SetRenderTargetColor(0, &view.colorTarget);
    }
    if (pDepth != nullptr) {
        width = static_cast<f32>(pDepth->GetWidth());
        height = static_cast<f32>(pDepth->GetHeight());
        view.depthTarget.Show(*pDepth, view.depthTarget.level, view.depthTarget.layer);
        view.depthTarget.SetZcullMemory(zcull);
        view.depthTarget.SetLayer(depthLayer);
        view.buffer.SetRenderTargetDepth(&view.depthTarget);
    }
    view.buffer.SetVirtualSize(width, height);
    view.buffer.SetPhysicalArea(0.0f, 0.0f, width, height);
}

void VolumeMask::CopyDepth(agl::DrawHolder& holder, u32 viewSlot, const agl::TextureSamplerData& depth) {
    VolumeMaskView& view = GetView(viewSlot);
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::VolumeMaskReducedepth);
    const agl::ShaderProgram& program = *variations.GetVariation(variations.GetOptionStride(0) * depthReduceOption);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 1;
    state.depthFunc = static_cast<u8>(nn::gfx::DepthFunc::Always);
    state.cullMode = static_cast<u8>(nn::gfx::Face::None);
    state.flags &= ~nn::util::ToUnderlying(agl::DrawState::BlendTarget::Target0);
    agl::record::Apply(state, holder);
    agl::record::BindProgram(program, holder);
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);

    // the first level the depth fits in twice (up to 5 halvings): drawn from the depth itself
    constexpr u32 kMostHalvings = 5;
    const u32 depthWidth = depth.GetWidth();
    u32 first = 0;
    if (view.width >= depthWidth << 1 && view.height >= depth.GetHeight() << 1) {
        const u32 depthHeight = depth.GetHeight();
        first = 1;
        while (first < kMostHalvings && view.width >= depthWidth << (first + 1) && view.height >= depthHeight << (first + 1)) ++first;
    }
    s32 levelCount = 0;
    for (s32 i = 0; i < VolumeMaskView::LevelCount; ++i) {
        if (view.pLevelDepths[i] != nullptr) levelCount = i + 1;
    }
    view.sourceSampler.SetFilterShared(0, 0, 1);

    const auto drawLevel = [&](const agl::TextureData& source, const agl::TextureData& target, const agl::GPUMemAddress& zcull,
                               u32 flags) {
        const nn::util::Float2 sizeRcp = {1.0f / static_cast<f32>(source.GetWidth()), 1.0f / static_cast<f32>(source.GetHeight())};
        view.sourceSampler.Show(source);
        agl::record::SetConstantVec2(program, holder, agl::VolumeMaskConstant::SizeRcp, sizeRcp);
        agl::record::BindTexture(program, holder, 0, view.sourceSampler);
        SetTargets(viewSlot, nullptr, &target, zcull, 0);
        BeginStep(view, holder, flags);
        DrawScreenQuad(holder);
        EndStep(view, holder, view.depthTarget);
    };
    if (first != 0 && view.pLevelDepths[first] != nullptr) {
        drawLevel(depth, *view.pLevelDepths[first], view.levelZcull[first], StepTargetFlag::Depth);
    }
    const agl::TextureData* pSource = &depth;
    agl::DynamicTexture* pPreviousTemp = nullptr;
    for (s32 level = static_cast<s32>(first) + 1; level < levelCount; ++level) {
        agl::DynamicTexture* pTarget = view.pLevelDepths[level];
        agl::DynamicTexture* pTemp = nullptr;
        const agl::GPUMemAddress noZcull;
        const agl::GPUMemAddress* pZcull = &view.levelZcull[level];
        if (pTarget == nullptr) {
            agl::DynamicTextureDesc desc;
            desc.pName = "volume mask - temp depth";
            desc.format = agl::TextureFormat::D32_Float;
            desc.width = nn::util::Max<u32>(pSource->GetWidth() >> 1, 1);
            desc.height = nn::util::Max<u32>(pSource->GetHeight() >> 1, 1);
            pTemp = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::VolumeMaskTempDepth);
            pTarget = pTemp;
            pZcull = &noZcull;
        }
        drawLevel(*pSource, *pTarget, *pZcull, view.reversesDepth != 0 ? StepTargetFlag::Depth | agl::record::TargetFlag::ClearDepthToZero
                                                                       : StepTargetFlag::Depth);
        agl::record::FreeTexture(pPreviousTemp);
        pPreviousTemp = pTemp;
        pSource = pTarget;
    }
    agl::record::FreeTexture(pPreviousTemp);
}

void VolumeMask::ReduceShadow(agl::DrawHolder& holder, u32 viewSlot) {
    if (shadowLevel == 0) return;
    VolumeMaskView& view = GetView(viewSlot);
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::VolumeMaskReducedepth);
    const u32 arrayOption = view.cascadeCount != 0 ? variations.GetOptionStride(1) : 0u;
    const agl::ShaderProgram& program = *variations.GetVariation(shadowReduceOption * variations.GetOptionStride(0) + arrayOption);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 1;
    state.depthFunc = static_cast<u8>(nn::gfx::DepthFunc::Always);
    state.cullMode = static_cast<u8>(nn::gfx::Face::None);
    state.flags &= ~nn::util::ToUnderlying(agl::DrawState::BlendTarget::Target0);
    agl::record::Apply(state, holder);
    agl::record::BindProgram(program, holder);
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);

    const u32 copyWidth2 = view.pShadowCopy->GetWidth() << 1;
    const u32 copyHeight2 = view.pShadowCopy->GetHeight() << 1;
    view.sourceSampler.SetFilterShared(0, 0, 1);
    const agl::GPUMemAddress noZcull;
    // the source sampled; each cascade drawn into its layer of the target
    const auto draw = [&](const agl::TextureData& source, const agl::TextureData& target) {
        const nn::util::Float2 sizeRcp = {1.0f / static_cast<f32>(source.GetWidth()), 1.0f / static_cast<f32>(source.GetHeight())};
        view.sourceSampler.Show(source);
        agl::record::SetConstantVec2(program, holder, agl::VolumeMaskConstant::SizeRcp, sizeRcp);
        agl::record::BindTexture(program, holder, 0, view.sourceSampler);
        for (u32 layer = 0; layer < static_cast<u32>(view.cascadeCount); ++layer) {
            SetTargets(viewSlot, nullptr, &target, noZcull, layer);
            const agl::Viewport viewport = agl::record::MakeViewport(view.buffer);
            agl::record::BeginTargets(view.buffer, holder, &viewport, StepTargetFlag::Depth);
            if (layer == 0) agl::record::SetViewport(viewport, holder, view.buffer);
            agl::record::SetConstantFloat(program, holder, agl::VolumeMaskConstant::ArrayIndex, static_cast<f32>(layer));
            DrawScreenQuad(holder);
            agl::record::PopTarget(view.buffer, holder);
        }
        agl::record::Barrier(*view.depthTarget.GetTexture(), holder, {nn::gfx::BarrierBit_OrderFragments});
    };
    const agl::TextureData* pSource = view.pShadowTexture;
    agl::DynamicTexture* pPreviousTemp = nullptr;
    while (copyWidth2 < pSource->GetWidth() && pSource->GetHeight() > copyHeight2) {
        agl::DynamicTextureDesc desc;
        desc.pName = "volume mask - temp shadow";
        desc.format = agl::TextureFormat::D32_Float;
        desc.type = view.cascadeCount != 0 ? agl::DynamicTextureShape::Type_2dArray : agl::DynamicTextureShape::Type_2d;
        desc.width = pSource->GetWidth() >> 1;
        desc.height = pSource->GetHeight() >> 1;
        desc.depth = static_cast<u32>(view.cascadeCount);
        agl::DynamicTexture& temp = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::VolumeMaskTempShadow);
        draw(*pSource, temp);
        agl::record::FreeTexture(pPreviousTemp);
        pPreviousTemp = &temp;
        pSource = &temp;
    }
    draw(*pSource, *view.pShadowCopy);
    agl::record::FreeTexture(pPreviousTemp);
}

void VolumeMask::DrawLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layerIndex) {
    VolumeMaskView& view = GetView(viewSlot);
    const VolumeMaskLayer& layer = GetLayer(layerIndex);
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::VolumeMaskLayer);
    const agl::ShaderProgram& program = *variations.GetVariation(static_cast<u32>(view.cascadeCount) * variations.GetOptionStride(0) +
                                                                 layer.pcfType * variations.GetOptionStride(1));
    SetTargets(viewSlot, view.GetLayerTexture(layerIndex), view.pLevelDepths[layer.level], view.levelZcull[layer.level], 0);
    const agl::Viewport viewport = agl::record::MakeViewport(view.buffer);
    agl::RenderBufferClearValues clear;
    for (f32 (&color)[4] : clear.colors) color[3] = 1.0f;
    clear.depth = view.reversesDepth != 0 ? 0.0f : 1.0f;
    agl::record::SetUpTargets(view.buffer, holder, viewport, StepTargetFlag::Color0, StepTargetFlag::Color0, clear);
    agl::record::SetViewport(viewport, holder, view.buffer);

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    state.depthFunc = static_cast<u8>((view.reversesDepth & 1u) != 0 ? nn::gfx::DepthFunc::Greater : nn::gfx::DepthFunc::Less);
    state.cullMode = static_cast<u8>(nn::gfx::Face::None);
    constexpr u8 kSrcAlpha = static_cast<u8>(nn::gfx::BlendFunc::SrcAlpha);
    constexpr u8 kOne = static_cast<u8>(nn::gfx::BlendFunc::One);
    state.blend[0].srcColor = kSrcAlpha;
    state.blend[0].srcAlpha = kSrcAlpha;
    state.blend[0].dstColor = kOne;
    state.blend[0].dstAlpha = kOne;
    state.flags |= nn::util::ToUnderlying(agl::DrawState::BlendTarget::Target0);
    agl::record::Apply(state, holder);
    agl::TextureSamplerData& shadow = shadowLevel == 0 ? *view.pShadowTexture : view.shadowSampler;
    agl::record::BindProgram(program, holder);
    SetLayerConstants(program, holder, view, layer, shadow, view.projection, view.reversesDepth == 1, view.matrices);
    agl::record::BindTexture(program, holder, 1, shadow);

    const f32 start = GetLayerStart(view, layer);
    const f32 range = GetLayerRange(layer, start);
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);
    // the slices from the farthest in, until one is not past the near distance
    const bool isEven = layer.sliceExponent == 1.0f;
    for (u32 slice = layer.sliceCount; slice-- != 0;) {
        const f32 fraction = static_cast<f32>(slice) / static_cast<f32>(static_cast<s32>(layer.sliceCount) - 1);
        f32 distance = nn::util::math::fma(range, isEven ? fraction : nn::util::math::pow(fraction, layer.sliceExponent), start);
        if (view.nearDistance >= distance) break;
        distance += kDistanceBias;
        agl::record::SetConstantVec4(program, holder, agl::VolumeMaskConstant::LayerTrans,
                                     {distance * view.frustumScale.x, distance * view.frustumScale.y, distance, static_cast<f32>(slice)});
        DrawScreenQuad(holder);
    }
    EndStep(view, holder, view.colorTarget);
}

void VolumeMask::RaymarchLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layerIndex) {
    VolumeMaskView& view = GetView(viewSlot);
    const VolumeMaskLayer& layer = GetLayer(layerIndex);
    const agl::ShaderProgramVariations& variations = agl::record::GetSystemProgramVariations(agl::SystemShaderProgram::VolumeMaskRaymarch);
    const agl::ShaderProgram& program = *variations.GetVariation(static_cast<u32>(view.cascadeCount) * variations.GetOptionStride(0) +
                                                                 layer.pcfType * variations.GetOptionStride(1));
    const agl::GPUMemAddress noZcull;
    SetTargets(viewSlot, view.GetLayerTexture(layerIndex), nullptr, noZcull, 0);
    const agl::Viewport viewport = agl::record::MakeViewport(view.buffer);
    agl::RenderBufferClearValues clear;
    clear.depth = 1.0f;
    agl::record::SetUpTargets(view.buffer, holder, viewport, StepTargetFlag::Color0, StepTargetFlag::Color0, clear);
    agl::record::SetViewport(viewport, holder, view.buffer);

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.cullMode = static_cast<u8>(nn::gfx::Face::None);
    state.flags &= ~nn::util::ToUnderlying(agl::DrawState::BlendTarget::Target0);
    agl::record::Apply(state, holder);
    agl::TextureSamplerData& shadow = shadowLevel == 0 ? *view.pShadowTexture : view.shadowSampler;
    // the cascades' matrices from view space
    nn::util::MatrixRowMajor4x4f shadowProjections[VolumeMaskView::MaxCascades];
    for (s32 i = 0; i < view.cascadeCount; ++i) {
        shadowProjections[i] = nn::util::MatrixMultiplyFusedWLast(view.matrices[i], view.viewInverse);
    }
    // (without cascades the engine builds no matrix and gives the place of the first, which its draw state shares: the
    // state's first bytes. The sun shadow has at least one cascade, so no view comes here without)
    static_assert(sizeof(agl::DrawState) >= sizeof(nn::util::MatrixRowMajor4x4f));
    if (view.cascadeCount == 0) std::memcpy(&shadowProjections[0], &state, sizeof(shadowProjections[0]));
    agl::record::BindProgram(program, holder);
    SetLayerConstants(program, holder, view, layer, shadow, nn::util::MatrixMultiply(kClipToTexture, view.projection),
                      (view.reversesDepth & 1u) != 0, shadowProjections);

    view.sourceSampler.SetFilterShared(1, 1, 2);
    view.sourceSampler.Show(*view.pLevelDepths[layer.level]);
    agl::record::BindTexture(program, holder, 1, shadow);
    agl::record::BindTexture(program, holder, 0, view.sourceSampler);
    const f32 start = GetLayerStart(view, layer);
    agl::record::SetConstantVec4(program, holder, agl::VolumeMaskConstant::LayerTrans,
                                 {view.frustumScale.x, view.frustumScale.y, GetLayerRange(layer, start), start + kDistanceBias});
    const agl::VertexArray& quad = agl::record::GetShapeVertexArrays().screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);
    DrawScreenQuad(holder);
    EndStep(view, holder, view.colorTarget);
}

void VolumeMask::ResolveLayer(agl::DrawHolder& holder, u32 viewSlot, u32 layerIndex) {
    VolumeMaskView& view = GetView(viewSlot);
    const VolumeMaskLayer& layer = GetLayer(layerIndex);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~nn::util::ToUnderlying(agl::DrawState::BlendTarget::Target0);
    state.cullMode = static_cast<u8>(nn::gfx::Face::None);
    agl::record::Apply(state, holder);

    const agl::DynamicTexture& source = *view.GetLayerTexture(layerIndex);
    const u32 width = source.GetWidth();
    const u32 height = source.GetHeight();
    agl::DynamicTextureDesc desc;
    desc.pName = "volume mask - temp depth";
    desc.format = static_cast<agl::TextureFormat>(layerFormat);
    desc.width = width;
    desc.height = height;
    agl::DynamicTexture* pTemp = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::VolumeMaskBlurTemp);
    const agl::Viewport rectangle = agl::record::MakeRectangle(0.0f, 0.0f, static_cast<f32>(width), static_cast<f32>(height));
    view.sourceSampler.SetFilterShared(1, 1, 2);
    view.sourceSampler.Show(source);
    agl::record::TextureDraw draw;
    draw.pSampler = &view.sourceSampler;
    draw.pViewport = &rectangle;
    draw.pScale = kWholeScale;
    draw.pPosition = kOrigin;
    const agl::GPUMemAddress noZcull;

    SetTargets(viewSlot, pTemp, nullptr, noZcull, 0);
    BeginStep(view, holder, StepTargetFlag::Color0);
    agl::record::DrawBlur(holder, draw, layer.blurKernel, true);
    EndStep(view, holder, view.colorTarget);

    view.sourceSampler.Show(*pTemp);
    SetTargets(viewSlot, view.GetOutput(layerIndex), nullptr, noZcull, 0);
    BeginStep(view, holder, 0);
    agl::record::DrawBlur(holder, draw, layer.blurKernel, false);
    EndStep(view, holder, view.colorTarget);
    agl::record::FreeTexture(pTemp);
}

void VolumeMask::EndView(u32 viewSlot) {
    VolumeMaskView& view = GetView(viewSlot);
    for (u32 i = 0; i < view.heldOutputCount; ++i) agl::record::FreeTexture(view.GetOutput(i));
}

void VolumeMask::FreeTextures(u32 viewSlot) {
    VolumeMaskView& view = GetView(viewSlot);
    for (s32 i = 0; i < layerCount; ++i) {
        agl::record::FreeTexture(view.GetLayerTexture(static_cast<u32>(i)));
        const u8 level = pLayers[i].level;
        agl::record::FreeTexture(view.pLevelDepths[level]);
        agl::GPUMemAddress& zcull = view.levelZcull[pLayers[i].level];
        zcull.offset = 0;
        zcull.pPool = nullptr;
        zcull.pBlock = nullptr;
    }
    agl::record::FreeTexture(view.pShadowCopy);
}

}  // namespace gsys
