#include "agl/agl_DrawRecord.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "gsys/gsys_PostStage.h"
#include "gsys/gsys_RenderPipeline.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

constexpr u32 kTargetDepth = 0x100;   // (SetUpTargets' bits)
constexpr u32 kTargetColor0 = 1u << 0;

enum Key : u32 { Key_Inner, Key_Outer, Key_InnerProbe, Key_OuterProbe };

agl::RenderBufferClearValues MakeClearValues() {
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) color[3] = 1.0f;
    values.depth = 1.0f;
    return values;
}

void WaitForDepth(agl::DrawHolder& holder) {
    constexpr u32 kTargetBarrier = 0x12;
    constexpr u32 kL2Cache = 0x100;
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

/// The part's stored key, over the view's first queue
PassCallKey MakeCall(const ColorCopyPass::TexturePart& part, RenderQueue& queue, Key key) {
    PassCallKey call;
    call.key = part.pKeys[key < part.keyCount ? key : 0u];
    call.pQueue = &queue;
    call.range = 0xffffffff00000000ull;   // from 0, the whole queue
    return call;
}

agl::DynamicTexture& Allocate(const ColorCopyPass::TexturePart& part, agl::DrawHolder& holder, const char* pName,
                              agl::TextureFormat format, engine::TexturePlace place) {
    constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = part.width;
    desc.height = part.height;
    desc.unk30 = kTextureOption;
    return agl::record::AllocateTexture(holder, desc, place);
}

void Free(agl::DynamicTexture& texture) {
    void* pTexture = &texture;
    agl::record::FreeTexture(pTexture);
}

}  // namespace

void ColorCopyPass::TexturePart::DrawDepthProbes(agl::DrawHolder& holder, u32 viewSlot, RmViewRecord& view) {
    constexpr u8 kFlag_Depths = 1u << 0;
    constexpr u8 kFlag_Probes = 1u << 1;
    RenderQueue* pQueue = view.pQueues;
    const auto hasItems = [&](u32 mask) { return pQueue != nullptr && pQueue->recordCount > 0 && (pQueue->presentMask & mask) != 0; };
    const bool hasModels = hasItems(itemMask);
    const bool drawsDepths = hasModels && (flags & kFlag_Depths) != 0;
    const bool drawsProbes = (hasModels || hasItems(probeItemMask)) && (flags & kFlag_Probes) != 0;
    if (!drawsDepths && !drawsProbes) return;

    agl::DynamicTexture& inner = Allocate(*this, holder, "inner_depth_tex", agl::TextureFormat::D32_Float, engine::TexturePlace::ProbeInnerDepth);
    agl::DynamicTexture& outer = Allocate(*this, holder, "outer_depth_tex", agl::TextureFormat::D32_Float, engine::TexturePlace::ProbeOuterDepth);
    agl::record::LocalDepthTarget depth;
    depth.SetTexture(&inner);
    agl::record::LocalBuffer buffer;
    buffer.buffer.SetRenderTargetDepth(&depth.Get());
    buffer.SetSize(agl::record::GetSize(depth.Get()));
    agl::record::SetViewport(holder, buffer.viewport, buffer.buffer);

    const agl::RenderBufferClearValues clearValues = MakeClearValues();
    const auto drawDepth = [&](const agl::DynamicTexture& texture, Key key) {
        depth.SetTexture(&texture);
        agl::record::SetUpTargets(holder, buffer.buffer, buffer.viewport, kTargetDepth, kTargetDepth, clearValues);
        PassCallKey call = MakeCall(*this, *pQueue, key);
        DrawPassKey(view, holder, call);
        agl::record::PopTarget(holder);
    };
    if (drawsDepths) {
        drawDepth(inner, Key_Inner);
        drawDepth(outer, Key_Outer);
    }
    View& kept = pViews[viewSlot < viewCount ? viewSlot : 0u];
    kept.pTextureA = &inner;
    kept.pTextureB = &outer;
    if (!drawsProbes) return;

    agl::DynamicTexture& innerProbe =
        Allocate(*this, holder, "inner_depth_probe_tex", agl::TextureFormat::D32_Float, engine::TexturePlace::ProbeInner);
    agl::DynamicTexture& outerProbe =
        Allocate(*this, holder, "outer_depth_probe_tex", agl::TextureFormat::D32_Float, engine::TexturePlace::ProbeOuter);
    drawDepth(innerProbe, Key_InnerProbe);
    drawDepth(outerProbe, Key_OuterProbe);
    WaitForDepth(holder);

    agl::DynamicTexture& mask = Allocate(*this, holder, "inner_mask_probe", agl::TextureFormat::R32_G32_Float, engine::TexturePlace::ProbeMask);
    {
        agl::record::LocalColorTarget color;
        color.SetTexture(&mask);
        buffer.buffer.SetRenderTargetColor(0, &color.Get());
        agl::record::SetUpTargets(holder, buffer.buffer, buffer.viewport, kTargetColor0, kTargetColor0, clearValues);
        constexpr u32 kRedGreen = 3;
        agl::DrawState state;
        agl::record::Initialize(state);
        state.depthTest = 0;
        state.depthWrite = 0;
        state.flags &= ~1u;
        state.colorMask = (state.colorMask & ~0xfu) | kRedGreen;
        agl::record::Apply(holder, state);

        const agl::ShaderProgram& program = *pMaskProgram->pVariations->pDefault;
        agl::record::BindProgram(holder, program);
        {
            agl::record::Sampler first(true);
            first.Set(&innerProbe);
            first.Bind(holder, program, 0);
            agl::record::Sampler second(true);
            second.Set(&outerProbe);
            second.Bind(holder, program, 1);
            DrawScreenQuad(holder);
        }
        agl::record::PopTarget(holder);
        kept.pMask = &mask;
        reinterpret_cast<agl::TextureSamplerData&>(kept.input).Show(mask);
        reinterpret_cast<agl::TextureSamplerData&>(kept.inputB).Show(mask);
    }
    Free(innerProbe);
    Free(outerProbe);
}

}  // namespace gsys
