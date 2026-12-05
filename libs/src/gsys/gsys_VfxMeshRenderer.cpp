// gsys' two renderers of effects that draw one mesh for all particles: the volumes, and the radial blur's amount.
#include "gsys/gsys_VfxMeshRenderer.h"

#include "../vfx/vfx_RendererResources.h"
#include "../vfx/vfx_PrimitiveDrawInfo.h"
#include "agl/agl_RecordSampler.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ColorCopy.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/vfx/vfx_ModulePrimitive.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"

namespace gsys {
namespace {

/// The renderer of the radial blur
struct RadialBlurRenderer {
    u8 reserved000[0x1d8] = {};
    nn::vfx::Primitive* pPrimitive = nullptr;   // null: a quad
};

/// The blur's small texture: around its angle it repeats
void BindBlurTexture(void* pTexture, VfxGfxContext& context) {
    constexpr s32 kSlot = 21;
    constexpr u8 kLinear = 1;
    constexpr u8 kNoMip = 0;
    constexpr u8 kRepeat = 1;
    constexpr u8 kClamp = 7;
    agl::record::Sampler sampler(true);
    sampler.Set(pTexture);
    auto& data = reinterpret_cast<agl::TextureSamplerData&>(sampler.Get());
    data.desc.magFilter = data.desc.minFilter = kLinear;
    data.desc.mipFilter = kNoMip;
    data.desc.wrap[0] = kRepeat;
    data.desc.wrap[1] = data.desc.wrap[2] = kClamp;
    data.dirty |= ShadowTextureSampler::Dirty_Filter | ShadowTextureSampler::Dirty_Wrap;
    data.Refresh();
    const u64 handle = data.GetHandle();
    void* pCmd = context.commandBuffer.GetNativeCommandBuffer();
    nn::gfx::CommandBuffer cmd(pCmd);
    for (const agl::ShaderStage stage : {agl::ShaderStage::Vertex, agl::ShaderStage::Fragment, agl::ShaderStage::Compute}) {
        cmd.BindTexture(static_cast<u32>(stage), kSlot, handle);
    }
}

}  // namespace

void BindVfxMeshResource(const nn::vfx::RendererResource& resource, const nn::vfx::ModulePrimitive* pOverride,
                         nn::gfx::CommandBuffer* pCmd, nn::vfx::RenderInfo& info) {
    constexpr u32 kAllStages = 0x1ff;
    const auto& mesh = static_cast<const nn::vfx::MeshResource&>(resource);
    const s8 variationIndex = mesh.variationIndex[info.variation];
    if (variationIndex < 0) return;
    const nn::vfx::VariationRecord& variation = mesh.variations.pItems[variationIndex];
    const nn::vfx::Emitter& emitter = *info.pEmitter;

    pCmd->SetShader(variation.pShader, kAllStages);
    nn::vfx::BindRenderState(pCmd, &mesh.blendState, &mesh.depthStencilState, &mesh.rasterizerState);
    nn::vfx::BindEmitterC14Buffers(pCmd, info, variation, info.drawPass);
    emitter.GetBuffer288()->BindSlots(pCmd, variation.emitterBlock288, variation.emitterBlock288.kind,
                                      emitter.IsCpuEmitter() ? info.drawPass : 0);
    const nn::vfx::VertexBufferSlot& particles = mesh.particleBlocks.pItems[variationIndex];
    if (particles.vertexSlot >= 0) {
        if (particles.kind == nn::vfx::BufferKind_Storage) {
            emitter.GetParticleBuffer()->BindStorageBuffer(pCmd, particles.vertexSlot, nn::gfx::ShaderStage_Vertex, info.drawPass);
        } else if (particles.kind == nn::vfx::BufferKind_Uniform) {
            emitter.GetParticleBuffer()->BindConstantBuffer(pCmd, particles.vertexSlot, nn::gfx::ShaderStage_Vertex, info.drawPass);
        }
    }
    if (variation.vertexState.IsPresent()) pCmd->SetVertexState(&variation.vertexState);
    nn::vfx::BindVertexBuffers(pCmd, variation, pOverride, mesh.pPrimitive, info);
}

void DrawVfxRadialBlur(const nn::vfx::Renderer& renderer, nn::gfx::CommandBuffer* pCmd, nn::vfx::RenderInfo& info) {
    const nn::vfx::CameraBlock& camera = *info.pCamera;
    if (camera.method != VfxDrawMethod_RadialBlur) return;
    const auto& scene = *reinterpret_cast<const ColorCopyPass*>(scene::GetObject<EnvPlayer>(engine::GetAddresses().pWorld).pScene);
    ColorCopyPass::EndTargets::View& view = *scene.pEndTargets->ppViews[0];
    view.isWanted = 1;
    if (view.pTexture == nullptr) return;
    BindBlurTexture(view.pTexture, *static_cast<VfxGfxContext*>(camera.pGfxContext));

    const nn::vfx::ModulePrimitive* pOverride = renderer.FindModulePrimitive(info);
    const s32 count = info.pEmitter->GetLiveCount();
    if (count <= 0) return;
    const nn::vfx::Primitive* pPrimitive = reinterpret_cast<const RadialBlurRenderer&>(renderer).pPrimitive;
    nn::vfx::DrawPrimitive(pCmd, pOverride, pPrimitive, count, 0, info);
}

}  // namespace gsys
