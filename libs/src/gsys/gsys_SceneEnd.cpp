#include <algorithm>
#include <atomic>

#include "agl/agl_ComputeList.h"
#include "agl/agl_DepthBufferDraw.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_GpuEvent.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_WorldEnv.h"
#include "nvn/nvn_Procs.h"

// The scene's passes at the points after the translucent models (pass_vrs_bilateral)

namespace gsys {

using namespace scene;

namespace {

constexpr u32 kVfxMethod_Start = 6;
constexpr u32 kDirty_Settings = 0xf;   // (a sampler's: the texture, the wraps, the filters and the LODs)
constexpr u32 kVfxMethod_Target = 0x1d;
constexpr u32 kProgram_Fade = 59;
constexpr u32 kConstant_Color = 9;
constexpr u32 kConstant_Scale = 0x1b;
constexpr s32 kTexture_Cells = 20;

/// The system's own textures that take the place of a view's freed ones
struct FallbackTextures {
    u8 reserved00[0x18] = {};
    const void* pSurfaces = nullptr;   // +0x18
    u8 reserved20[0x38] = {};
    const void* pOutput = nullptr;     // +0x58
    u8 reserved60[0x60] = {};
    const void* pInputB = nullptr;     // +0xc0
};
static_assert(NN_OFFSETOF(FallbackTextures, pOutput) == 0x58);
static_assert(NN_OFFSETOF(FallbackTextures, pInputB) == 0xc0);

struct Programs {
    struct Entry {
        u8 reserved00[8] = {};
        const agl::ShaderProgramVariations* pVariations = nullptr;   // +0x08
    };
    u8 reserved00[0x10] = {};
    const Entry* const* ppEntries = nullptr;   // +0x10
};
static_assert(NN_OFFSETOF(Programs, ppEntries) == 0x10);

const FallbackTextures& GetFallbacks() { return GetObject<FallbackTextures>(engine::GetAddresses().pSystemTextures); }

void ShowFallback(u8* pSampler, const void* pTexture) {
    agl::record::SetSamplerTexture(pSampler, *static_cast<const agl::record::ShownTexture*>(pTexture));
}

/// What ShowMeanwhile replaced is shown again
void PutBack(RmViewRecord& view, s32 slot) {
    auto& table = reinterpret_cast<agl::SystemTextureTable&>(view);
    auto*& pSaved = reinterpret_cast<agl::TextureSamplerData*&>(table.slots[slot].unk00);
    if (pSaved == nullptr) return;
    SetTexture(view, slot, pSaved);
    pSaved = nullptr;
}

void FreeDrawnLights(LocalShadowManager& shadows) {
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&shadows.mutex);
    for (s32 i = 0; i < shadows.activeLightCount; ++i) {
        LocalShadowLight& light = *shadows.ppActiveLights[i]->pLight;
        if ((light.flags & LocalLightFlag::kDrawn) == 0) continue;
        if ((light.state & 1) != 0) agl::record::FreeTexture(light.depthTarget.pTexture);
        std::atomic_ref<u32>(light.flags).fetch_and(~LocalLightFlag::kDrawn);
    }
    calls.unlock_mutex(&shadows.mutex);
}

void DrawQuad(agl::DrawHolder& holder) {
    const auto& arrays = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad;
    agl::record::BindVertexStates(holder, arrays);
    agl::record::BindVertexBuffers(holder, arrays);
    const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
    const auto& quad = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
    agl::record::DrawIndices(holder, quad, quad.primitive, 1);
}

}  // namespace

void ColorCopyPass::CellDraw::Draw(agl::DrawHolder& holder, u32 viewSlot, const RenderPipeline& pipeline, RmViewRecord& view) const {
    constexpr u8 kDepthFunc = 4;
    if (isOn != 1) return;
    agl::DepthBufferEx& depth = pipeline.pPassConfig->GetEntry(viewSlot).depthBuffer;
    const EnvA58* pPost = pipeline.viewHelper.pPost70;
    if ((depth.flags08 & agl::DepthBufferEx::Flag08_ReadDepthGrid) == 0 || pPost == nullptr || pPost->isOn != 1) return;

    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 1;
    state.depthFunc = kDepthFunc;
    state.flags &= ~1u;
    agl::record::Apply(holder, state);

    const agl::ShaderProgram& program = *pProgram->pVariations->GetVariation(isSecondProgram != 0 ? 1u : 0u);
    agl::record::BindProgram(holder, program);
    RenderViewCamera& camera = *view.pCameras;
    camera.flags46a |= RenderViewCamera::Flag46a_Started;
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, camera.viewBlock, program.GetUniformBlockLocation(0), 0);
    const f32 values[4] = {pPost->distance - offset, scale, limit, 0.0f};
    agl::UniformBlock& block = agl::GetUniformRing().Allocate(values, sizeof values);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(1), 0);
    agl::record::ResolveProgram(program.state.lock, program);
    const auto& grid = reinterpret_cast<const agl::record::DepthGridBlocks&>(depth);
    agl::record::BindBlock(holder, grid.views[depth.currentSlot].block, program.GetStorageBlockLocation(0), 0);
    agl::record::BindTexture(holder, program, 0,
                             *static_cast<agl::TextureSampler*>(const_cast<void*>(view.pTextures[kTexture_Cells])));
    const u32 cells = depth.gridX * depth.gridY;
    if (cells != 0) nvn::GetProcs().CommandBufferDrawArrays(holder.pCommands, 0, 0, static_cast<s32>(cells));
}

void ColorCopyPass::EndTargets::FreeTexture(View& view) {
    view.isOther = ~view.isOther & 1;
    agl::record::FreeTexture(view.pTexture);
}

void ColorCopyPass::EndTargets::Draw(agl::DrawHolder& holder, u32 viewSlot, const agl::RegisteredTextureData& picture) {
    constexpr f32 kPi = 3.14159274f;
    constexpr u32 kOption = 4;   // (meaning U)
    constexpr u8 kWrap = 6;
    View& view = *ppViews[viewSlot];
    if (view.isWanted != 1) return;
    view.isWanted = 0;

    constexpr u16 k2dArray = 3;
    const u32 pictureWidth = std::max<u32>(picture.shape.width, 1);
    const u32 pictureHeight = picture.shape.type == k2dArray ? picture.shape.height : std::max<u32>(picture.shape.height, 1);
    const agl::record::Size size = {static_cast<f32>(pictureWidth), static_cast<f32>(pictureHeight)};
    const f32 side = std::min(size.width, size.height);
    const agl::record::Size small = {view.angleScale * kPi * side, side * view.distanceScale};
    if (view.pTexture != nullptr) FreeTexture(view);
    agl::DynamicTextureDesc desc;
    desc.pName = "radial_blur_half_buffer";
    desc.format = picture.format;
    desc.width = static_cast<u32>(small.width);
    desc.height = static_cast<u32>(small.height);
    desc.unk30 = kOption;
    view.pTexture = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::RadialBlurPicture);
    const agl::record::ShownTexture& texture = agl::record::GetShown(view.pTexture);
    {
        agl::record::LocalColorTarget target;
        target.SetTexture(view.pTexture);
        agl::record::LocalBuffer buffer;
        buffer.buffer.SetRenderTargetColor(0, &target.Get());
        buffer.SetSize(small);
        agl::record::BeginTargets(holder, buffer.buffer, 0);
        agl::record::SetViewport(holder, buffer.viewport, buffer.buffer);

        view.block.FlipCopy();
        const f32 values[12] = {size.width,    size.height,    small.width,   small.height,  view.center[0], view.center[1],
                                view.unk10[0], view.unk10[1], view.unk18,     0.0f,          0.0f,           0.0f};
        nn::util::CopyMemory(view.block.GetMemberAddress(0), values, sizeof values);
        view.block.FlushCurrentCopy();

        agl::record::Sampler sampler(true);
        auto& data = reinterpret_cast<agl::TextureSamplerData&>(sampler.Get());
        data.Show(picture);
        data.desc.minLod = data.desc.maxLod = data.desc.lodBias = 0.0f;
        data.desc.mipFilter = 0;
        for (u8& wrap : data.desc.wrap) wrap = kWrap;
        data.dirty |= kDirty_Settings;

        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.unk02 = 0;
        state.flags &= ~1u;
        agl::record::Apply(holder, state);
        agl::record::BindProgram(holder, *pProgram);
        agl::record::ResolveProgram(pProgram->state.lock, *pProgram);
        agl::record::BindBlock(holder, view.block, pProgram->GetUniformBlockLocation(0), 0);
        agl::record::BindTexture(holder, *pProgram, 0, sampler.Get());
        DrawQuad(holder);
        agl::record::PopTarget(holder);
        if (texture.memory.pPool != nullptr) Barrier(holder, kTargetBarrier);
    }
}

void ColorCopyPass::DrawEnd(const ColorCopyEvent& event) {
    if (event.kind == ColorCopyEvent::Kind_Second) return DrawEndSecond(event);
    if (event.kind != ColorCopyEvent::Kind_View) return;
    switch (event.phase) {
        case Phase_EndStart: return DrawEndStart(event);
        case Phase_EndTarget: return DrawEndTarget(event);
        case Phase_EndFog: return DrawEndFog(event);
        case Phase_EndFree: return DrawEndFree(event);
        default: return;
    }
}

void ColorCopyPass::DrawEndStart(const ColorCopyEvent& event) {
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    RenderPassConfig& config = *event.pPipeline->pPassConfig;
    const u32 viewSlot = view.viewSlot;
    {
        agl::DrawHolder compute;
        agl::BeginComputeList(compute, &holder, listOptions & ListOption_Compute, 0, kAnySortKey);
        agl::GpuEventManager& manager = agl::GpuEventManager::Get();
        const u32 value = static_cast<u32>(agl::GpuEventManager::TakeValue());
        const u16 number = static_cast<u16>(manager.TakeEvent());
        manager.Signal(holder, number, value);
        manager.Wait(compute, number, value);
        agl::DepthBufferDraw& depth = agl::DepthBufferDraw::Get(config.GetEntry(viewSlot).depthBuffer);
        depth.flags |= agl::DepthBufferDraw::Flag_EndGrid;
        depth.DispatchEnd(UsesCompute(ListOption_DepthEnd) ? compute : holder, true);
    }
    BeginView(holder, view);
    engine::GetCalls().vfx_draw_scene_method(&view, &holder, &config, kVfxMethod_Start, 0, 0, nullptr, 0);
    scene::EndView(holder, view);
    pCellDraw->Draw(holder, viewSlot, *event.pPipeline, view);
}

void ColorCopyPass::DrawEndTarget(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const auto& targets = reinterpret_cast<const agl::record::ViewTargets&>(view);
    agl::record::ShownTexture& target = agl::record::GetShown(*targets.pBuffer->GetRenderTargetColor(0));
    pEndTargets->Draw(holder, view.viewSlot, target);
    BeginView(holder, view);
    calls.vfx_draw_scene_method(&view, &holder, event.pPipeline->pPassConfig, kVfxMethod_Target, 0, 0, nullptr, 0);
    scene::EndView(holder, view);
    if (target.memory.pPool != nullptr) Barrier(holder, kTargetBarrier);
}

void ColorCopyPass::DrawEndFog(const ColorCopyEvent& event) {
    BeginView(*event.pHolder, *event.pView);
    pDispatchSource->DrawReduced(*event.pHolder, event.pView->viewSlot, *event.pView);
    scene::EndView(*event.pHolder, *event.pView);
}

void ColorCopyPass::FreeEndTextures(RmViewRecord& view) {
    const u32 viewSlot = view.viewSlot;
    PutBack(view, kTexture_Surfaces);
    if ((pMiddle->flags & 1) != 0) {
        agl::record::FreeTexture(pMiddle->pTexture);
        ShowFallback(pMiddle->texture, GetFallbacks().pSurfaces);
    }
    PutBack(view, kTexture_PartOutput);
    TexturePart::View& part = pTexturePart->pViews[viewSlot < pTexturePart->viewCount ? viewSlot : 0u];
    if (part.pOutput != nullptr) {
        agl::record::FreeTexture(part.pOutput);
        ShowFallback(part.output, GetFallbacks().pOutput);
    }
    EndTargets::FreeTexture(*pEndTargets->ppViews[viewSlot]);

    SampledViews::View& sampled = pSampledViews->pViews[viewSlot < pSampledViews->viewCount ? viewSlot : 0u];
    for (u32 i = 0; i < sampled.entryCount; ++i) agl::record::FreeTexture(sampled.pEntry[i].pMoved);
    FreeDrawnLights(reinterpret_cast<LocalShadowManager&>(*pLocalShadows));
    SceneDispatchSource::View& source = pDispatchSource->GetView(viewSlot);
    agl::record::FreeTexture(source.pTextureD);
    agl::record::FreeTexture(source.pTextureC);
    agl::record::FreeTexture(source.pTextureE);
    pDispatchSource->flags = 0;
    if (part.pMask != nullptr) {
        agl::record::FreeTexture(part.pMask);
        ShowFallback(part.input, GetFallbacks().pSurfaces);
        ShowFallback(part.inputB, GetFallbacks().pInputB);
    }
}

void ColorCopyPass::DrawEndFree(const ColorCopyEvent& event) {
    const engine::Calls& calls = engine::GetCalls();
    agl::DrawHolder& holder = *event.pHolder;
    RmViewRecord& view = *event.pView;
    const u32 viewSlot = view.viewSlot;
    FreeEndTextures(view);
    if (pMiddleTextures != nullptr) {
        const auto& targets = reinterpret_cast<const agl::record::ViewTargets&>(view);
        agl::record::ShownTexture& target = agl::record::GetShown(*targets.pBuffer->GetRenderTargetColor(0));
        EnvPost1a48* pPost = event.pPipeline->viewHelper.pPost60;
        const bool hasPost = pPost != nullptr && pPost->isOn == 1 && (pPost->viewMask >> (viewSlot & 0x1f) & 1) != 0;
        void* pInput = hasPost ? &pPost->pViews[viewSlot < pPost->viewCount ? viewSlot : 0u] : nullptr;
        calls.pass_bilateral_grid(pMiddleTextures, &holder, &target, viewSlot);
        calls.pass_bilateral_grid_compute(pMiddleTextures, &holder, &target, pInput, nullptr, viewSlot);
    }
    if (pOptional != nullptr && pOptional->hasShadingRates == 1) {
        const auto& procs = nvn::GetProcs();
        procs.CommandBufferBindShadingRateImage(holder.pCommands, nullptr, 0);
        for (s32 i = 0; i < pOptional->rateCount; ++i) {
            procs.CommandBufferShadingRateImagePalette(holder.pCommands, static_cast<u32>(i), 0, nullptr);
        }
    }
    agl::DepthBufferDraw::Get(event.pPipeline->pPassConfig->GetEntry(viewSlot).depthBuffer).flags &= ~agl::DepthBufferDraw::Flag_EndGrid;
}

void ColorCopyPass::DrawEndSecond(const ColorCopyEvent& event) {
    constexpr u64 kSwitch_Fade = 1u << 9;
    constexpr u8 kDepthFunc = 6;
    constexpr u32 kTarget0 = 0xf;
    constexpr u32 kAlpha = 8;
    if (event.phase == ColorCopyEvent::Phase_End) return FreeDrawnLights(*pSecondLocalShadows);
    if (event.phase != ColorCopyEvent::Phase_Draw || (switches & kSwitch_Fade) == 0) return;
    agl::DrawHolder& holder = *event.pHolder;
    BeginView(holder, *event.pView);
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 1;
    state.depthWrite = 0;
    state.depthFunc = kDepthFunc;
    state.flags &= ~1u;
    state.colorMask = (state.colorMask & ~kTarget0) | kAlpha;
    agl::record::Apply(holder, state);
    const auto& programs = GetObject<Programs>(engine::GetAddresses().pAglPrograms);
    const agl::ShaderProgram& program = *programs.ppEntries[kProgram_Fade]->pVariations->pDefault;
    agl::record::BindProgram(holder, program);
    const f32 color[4] = {0.0f, 0.0f, 0.0f, 1.0f - fade};
    agl::record::SetConstant(holder, program, kConstant_Color, color, sizeof color);
    const f32 one = 1.0f;
    agl::record::SetConstant(holder, program, kConstant_Scale, &one, sizeof one);
    DrawQuad(holder);
    scene::EndView(holder, *event.pView);
}

}  // namespace gsys
