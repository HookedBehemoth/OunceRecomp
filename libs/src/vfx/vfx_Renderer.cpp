// The renderers' binds and draws. Of the game's renderer modules two do something in a draw: one makes a mesh, one changes the
// number of instances.
#include "nn/vfx/vfx_Renderer.h"

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxMeshRenderer.h"
#include "nn/gfx/gfx_NvnBackend.h"
#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_GameModule.h"
#include "nn/vfx/vfx_ModulePrimitive.h"
#include "nn/vfx/vfx_System.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"
#include "vfx_PrimitiveDrawInfo.h"
#include "vfx_RendererResources.h"
#include "vfx_StripeRenderer.h"

namespace nn::vfx {
namespace {

void BindCachedTexturePair(nn::gfx::CommandBuffer* pCmd, const nn::gfx::DescriptorSlot* pTexture,
                           const nn::gfx::DescriptorSlot* pSampler, const s8 slots[2], s8 s0, s8 s1,
                           nn::gfx::DescriptorSlot& cacheId, u32& cacheS0, u32& cacheS1) {
    nn::gfx::DescriptorSlot t = *pTexture;
    nn::gfx::DescriptorSlot s = *pSampler;
    u8 s1Byte = static_cast<u8>(s1);
    if (s0 >= 0 && t.IsValid() && s.IsValid()) {
        pCmd->SetTextureAndSampler(s0, nn::gfx::ShaderStage_Vertex, t, s);
        t = *pTexture;
        s = *pSampler;
        s1Byte = static_cast<u8>(slots[1]);
    }
    if ((s1Byte & 0x80u) == 0 && t.IsValid() && s.IsValid()) {
        pCmd->SetTextureAndSampler(static_cast<s32>(s1Byte), nn::gfx::ShaderStage_Pixel, t, s);
        t = *pTexture;
    }
    cacheId = t;
    cacheS0 = static_cast<u32>(static_cast<s32>(s0));
    cacheS1 = static_cast<u32>(static_cast<s32>(s1));
}

void BindCallbackTexturePair(TextureBindCallback fn, nn::gfx::CommandBuffer* pCmd,
                             const nn::gfx::DescriptorSlot* pTexture, const nn::gfx::DescriptorSlot* pSampler, s8 s0, const s8 slots[2], TextureBindArgs& args) {
    if (s0 >= 0) {
        fn(pCmd, nn::gfx::ShaderStage_Vertex, s0, *pTexture, *pSampler, args);
    }
    const s8 s1 = slots[1];
    if (s1 >= 0) {
        fn(pCmd, nn::gfx::ShaderStage_Pixel, s1, *pTexture, *pSampler, args);
    }
}

// The particle sort of the game, when it has set one
void CallSort(ParticleSortCallback pFunction, SortRunEntry* pEntries, s32* pCount, ParticleSortArgs* pArgs) {
    engine::CallCode<void>("vfx_particle_sort", reinterpret_cast<void*>(pFunction), pEntries, pCount, pArgs);
}

}  // namespace

void BindEmitterC14Buffers(nn::gfx::CommandBuffer* pCmd, const RenderInfo& info, const VariationRecord& rec,
                           s32 copy) {
    if (const TemporaryBuffer* pEsetOwnerBuf = info.pEmitterSet->GetOwnerBuffer()) {
        BindRingBufferSlots(pCmd, pEsetOwnerBuf, rec.esetOwnerBlock, copy);
    }
    BindRingBufferSlots(pCmd, info.pEmitterSet->GetBuffer(), rec.esetBlock, copy);
    if (const TemporaryBuffer* pEmitterOwnerBuf = info.pEmitter->GetOwnerBuffer()) {
        BindRingBufferSlots(pCmd, pEmitterOwnerBuf, rec.emitterOwnerBlock, copy);
    }
    info.pEmitter->GetEmitterBuffer()->BindSlots(pCmd, rec.emitterBlock, rec.emitterBlock.kind, copy);
    info.pEmitter->GetEmitterBlock4f0()->BindSlots(pCmd, rec.emitterBlock4f0, copy);
}

void ViewParam::InitializeDefaults() {
    nn::util::FillMemory(this, 0, sizeof(*this));
    nearPlane = 0.1f;
    farPlane = 1000.0f;
    scale = 1.57079637f;  // pi / 2
    fovY = 1.57079637f;
    aspect = 0.0f;
    epsilon = 0.001f;
}

void BindRenderState(nn::gfx::CommandBuffer* pCmd, const nn::gfx::BlendState* pBlend,
                     const nn::gfx::DepthStencilState* pDepth, const nn::gfx::RasterizerState* pRaster) {
    pCmd->SetBlendState(pBlend);
    pCmd->SetDepthStencilState(pDepth);
    pCmd->SetRasterizerState(pRaster);
}

bool BindViewBlock(nn::gfx::CommandBuffer* pCmd, RenderInfo& info, const s8 slots[2], u64 alignment) {
    BindCache& c = info.cache;
    if (c.viewSlot0 == static_cast<u32>(static_cast<s32>(slots[0])) &&
        c.viewSlot1 == static_cast<u32>(static_cast<s32>(slots[1])) &&
        info.pView->blockHash == c.viewHash) {
        return true;
    }

    u8 src[TemporaryBuffer::ViewBlockSize];
    nn::util::FillMemory(src, 0, sizeof(src));
    nn::util::CopyMemory(src, info.pView, sizeof(ViewParam));

    nn::gfx::GpuAddress addr{};
    const bool fitted = info.pCoreRingBuffer->UploadBlock(
        &addr, info.pCoreCursor, src, TemporaryBuffer::ViewBlockSize, static_cast<s32>(info.bufferSlot), alignment);
    if (!fitted) return false;

    if (slots[0] != -1) {
        pCmd->SetConstantBuffer(slots[0], nn::gfx::ShaderStage_Vertex, addr, TemporaryBuffer::ViewBlockSize);
    }
    if (slots[1] != -1) {
        pCmd->SetConstantBuffer(slots[1], nn::gfx::ShaderStage_Pixel, addr, TemporaryBuffer::ViewBlockSize);
    }
    c.viewHash = info.pView->blockHash;
    c.viewSlot0 = static_cast<u32>(static_cast<s32>(slots[0]));
    c.viewSlot1 = static_cast<u32>(static_cast<s32>(slots[1]));
    return true;
}

void BindSystemTextures(nn::gfx::CommandBuffer* pCmd, RenderInfo& info, const s8 aSlots[2], const s8 bSlots[2],
                        const s8 cSlots[2]) {
    TextureBindArgs args{info.pSystem, info.pCamera, info.core, 0};
    BindCache& c = info.cache;
    SystemTextureSet& tex = info.textures;
    const nn::gfx::DescriptorSlot* const pSamplerAB = &tex.samplerAB;

    const s8 a0 = aSlots[0];
    if (const TextureBindCallback fnA = info.pSystem->GetTextureBindCallbackA()) {
        BindCallbackTexturePair(fnA, pCmd, &tex.textureA, pSamplerAB, a0, aSlots, args);
    } else {
        const s8 a1 = aSlots[1];
        if (!(c.textureASlot0 == static_cast<u32>(static_cast<s32>(a0)) &&
              c.textureASlot1 == static_cast<u32>(static_cast<s32>(a1)) && tex.textureA == c.textureAId)) {
            BindCachedTexturePair(pCmd, &tex.textureA, pSamplerAB, aSlots, a0, a1, c.textureAId, c.textureASlot0,
                                  c.textureASlot1);
        }
    }

    const TextureBindCallback fnB = info.pSystem->GetTextureBindCallbackB();
    const s8 b0 = bSlots[0];
    if (fnB) {
        BindCallbackTexturePair(fnB, pCmd, &tex.textureB, pSamplerAB, b0, bSlots, args);
    } else {
        const s8 b1 = bSlots[1];
        if (!(c.textureBSlot0 == static_cast<u32>(static_cast<s32>(b0)) &&
              c.textureBSlot1 == static_cast<u32>(static_cast<s32>(b1)) && tex.textureB == c.textureBId)) {
            BindCachedTexturePair(pCmd, &tex.textureB, pSamplerAB, bSlots, b0, b1, c.textureBId, c.textureBSlot0,
                                  c.textureBSlot1);
        }
    }

    nn::gfx::DescriptorSlot t = tex.textureC;
    nn::gfx::DescriptorSlot s = tex.samplerC;
    if (cSlots[0] >= 0 && t.IsValid() && s.IsValid()) {
        pCmd->SetTextureAndSampler(cSlots[0], nn::gfx::ShaderStage_Vertex, t, s);
        t = tex.textureC;
        s = tex.samplerC;
    }
    if (cSlots[1] >= 0 && t.IsValid() && s.IsValid()) {
        pCmd->SetTextureAndSampler(cSlots[1], nn::gfx::ShaderStage_Pixel, t, s);
    }
}

void BindResourceTextures(nn::gfx::CommandBuffer* pCmd, const ResourceArray<TextureListEntry>& textures,
                          const SlotPair* pSlots) {
    for (s32 idx = 0; idx < textures.count; ++idx) {
        const TextureListEntry& entry = textures.pItems[idx];
        if (!entry.texture.IsValid()) continue;
        const s8 vertexSlot = pSlots[idx].vertex;
        const s8 pixelSlot = pSlots[idx].pixel;
        if (vertexSlot >= 0 && entry.sampler.IsValid()) {
            pCmd->SetTextureAndSampler(vertexSlot, nn::gfx::ShaderStage_Vertex, entry.texture, entry.sampler);
        }
        if (pixelSlot >= 0 && entry.texture.IsValid() && entry.sampler.IsValid()) {
            pCmd->SetTextureAndSampler(pixelSlot, nn::gfx::ShaderStage_Pixel, entry.texture, entry.sampler);
        }
    }
}

bool BindParticleState(const ParticleResource* pRes, s32 variationIndex, nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    const VariationRecord& rec = pRes->variations.pItems[variationIndex];
    if (!BindViewBlock(pCmd, info, rec.viewSlots, pRes->viewBlockAlignment)) return false;

    BindRenderState(pCmd, &pRes->blendState, &pRes->depthStencilState, &pRes->rasterizerState);
    BindSystemTextures(pCmd, info, rec.frameBufferSlots, rec.depthBufferSlots, rec.curlNoiseSlots);
    BindEmitterC14Buffers(pCmd, info, rec, info.drawPass);
    BindResourceTextures(pCmd, rec.textures, rec.textureSlots.pItems);

    const bool isCpu = info.pEmitter->IsCpuEmitter();
    info.pEmitter->GetBuffer288()->BindSlots(pCmd, rec.emitterBlock288, rec.emitterBlock288.kind,
                                             isCpu ? info.drawPass : 0);

    const EmitterBuffer* pParticles = info.pEmitter->GetParticleBuffer();
    const VertexBufferSlot& pb = pRes->particleBlocks.pItems[variationIndex];
    if (pb.kind == BufferKind_Storage) {
        if (pb.vertexSlot >= 0) {
            pParticles->BindStorageBuffer(pCmd, pb.vertexSlot, nn::gfx::ShaderStage_Vertex, info.drawPass);
        }
    } else if (pb.kind == BufferKind_Uniform) {
        if (pb.vertexSlot >= 0) {
            pParticles->BindConstantBuffer(pCmd, pb.vertexSlot, nn::gfx::ShaderStage_Vertex, info.drawPass);
        }
    }

    if (rec.vertexState.IsPresent()) {
        pCmd->SetVertexState(&rec.vertexState);
    }
    return true;
}

namespace {

/// Binds what the renderer's resource has (the kinds not here have nothing)
void BindResource(nn::gfx::CommandBuffer* pCmd, Renderer& renderer, RenderInfo& info) {
    const RendererResource& resource = *renderer.GetResource();
    nn::gfx::NvnCommandBuffer command(*pCmd);
    switch (GetRendererKind(resource)) {
        case RendererKind::Particle:
            BindParticleResource(static_cast<const ParticleResource&>(resource), pCmd, &renderer, info);
            break;
        case RendererKind::StripeA:
        case RendererKind::StripeB:
        case RendererKind::StripeC:
            BindStripeResource(resource, &command, info);
            break;
        case RendererKind::RadialBlur:
        case RendererKind::Volume:
            gsys::BindVfxMeshResource(resource, renderer.FindModulePrimitive(info), &command, info);
            break;
        case RendererKind::Other:
            break;
    }
}

}  // namespace

void BindVertexBuffers(nn::gfx::CommandBuffer* pCmd, const VariationRecord& variation, const ModulePrimitive* pOverride,
                       const Primitive* pPrimitive, const RenderInfo& info) {
    if ((pOverride == nullptr && pPrimitive == nullptr) || variation.vertexAttributes.isSetUp != 1) return;
    PrimitiveDrawInfo primitiveInfo;
    SetupPrimitiveDrawInfo(&primitiveInfo, info);
    for (s32 i = 0; i < variation.vertexAttributes.count; ++i) {
        const nn::gfx::VertexAttributeStateInfo& attribute = variation.vertexAttributes.pItems[i];
        if (attribute.location < 0) continue;
        if (pOverride != nullptr) {
            pOverride->BindVertexBuffer(pCmd, attribute.bufferIndex);
        } else {
            // (A renderer's own primitive is always a mesh)
            static_cast<const MeshPrimitive*>(pPrimitive)->MeshPrimitive::BindVertexBuffer(pCmd, attribute.bufferIndex, primitiveInfo);
        }
    }
}

void DrawPrimitive(nn::gfx::CommandBuffer* pCmd, const ModulePrimitive* pOverride, const Primitive* pPrimitive, s32 instanceCount,
                   s32 baseInstance, const RenderInfo& info) {
    if (pOverride != nullptr) {
        pOverride->DrawInstanced(pCmd, instanceCount, baseInstance);
    } else if (pPrimitive != nullptr) {
        PrimitiveDrawInfo primitiveInfo;
        SetupPrimitiveDrawInfo(&primitiveInfo, info);
        static_cast<const MeshPrimitive*>(pPrimitive)->MeshPrimitive::DrawInstanced(pCmd, instanceCount, baseInstance, primitiveInfo);
    } else {
        constexpr s32 kQuadVertexCount = 4;
        nvn::GetProcs().CommandBufferDrawArraysInstanced(pCmd->GetNativeCommandBuffer(),
                                                         static_cast<u32>(nvn::DrawPrimitive::TriangleStrip), 0, kQuadVertexCount,
                                                         baseInstance, instanceCount);
    }
}

ModulePrimitive* Renderer::FindModulePrimitive(RenderInfo& info) const {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::PrimitiveOverride)]) {
        if (ModulePrimitive* pPrimitive = m_ppModules[index]->FindPrimitive(info)) return pPrimitive;
    }
    return nullptr;
}

s32 Renderer::ModifyInstanceCount(s32 count, RenderInfo& info) const {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::InstanceCount)]) {
        count = m_ppModules[index]->ModifyInstanceCount(count, info);
    }
    return count;
}

bool Renderer::SetupDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (!TestBit64(info.methodMask, info.rendererPass)) return false;
    if (info.pEmitterSet->IsOwnerGated() && (m_pResource == nullptr || !IsResourceReady(*m_pResource))) return false;
    BindResource(pCmd, *this, info);

    System& system = *info.pSystem;
    for (s32 i = 0; i < system.RendererBindCallbacksRef().size(); ++i) gsys::BindVfxRenderer(*this, info, *pCmd);
    if (system.IsPassDrawEnabled(info.rendererPass)) {
        PassDrawArgs args{
            info.pSystem, info.pEmitterSet, info.pEmitter, this, info.pCamera, info.rendererPass, info.variation,
        };
        for (const PassDrawCallback& callback : system.PassDrawCallbacksRef()) {
            if (callback.pFunction && TestBit64(callback.passMask, info.rendererPass)) {
                engine::CallCode<void>("vfx_pass_draw", reinterpret_cast<void*>(callback.pFunction), pCmd, &args);
            }
        }
    }
    if (system.HasPassBindCallbacks()) {
        const CallbackDrawArgs args = System::BuildCallbackDrawArgs(info);
        const u64 bit = 1ull << (static_cast<u32>(info.rendererPass) & 63u);
        for (s32 i = 0; i < system.PassBindCallbacksRef().size(); ++i) gsys::BindVfxPass(*this, bit, args);
    }
    return true;
}

void BindParticleResource(const ParticleResource& resource, nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    constexpr u32 kAllStages = 0x1ff;
    const s8 variationIndex = resource.variationIndex[info.variation];
    if (variationIndex < 0) return;
    const VariationRecord& variation = resource.variations.pItems[variationIndex];

    // (No module and no callback of the game does anything when a program is bound)
    nn::gfx::NvnCommandBuffer command(*pCmd);
    command.SetShader(variation.pShader, kAllStages);
    if (!BindParticleState(&resource, variationIndex, &command, info)) return;

    BindVertexBuffers(&command, variation, pRenderer->FindModulePrimitive(info), resource.pPrimitive, info);
}

bool ParticleRenderer::DrawParticles(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    const s32 live = emitter.GetLiveCount();
    if (live == 0 || !SetupDraw(pCmd, info)) return false;

    // (A mesh that is not ready: a quad. The module is asked in any case: it keeps its mesh from one call to the next)
    const ModulePrimitive* pModulePrimitive = FindModulePrimitive(info);
    const ModulePrimitive* pOverride = IsMeshReady() ? pModulePrimitive : nullptr;
    const Primitive* pPrimitive = IsMeshReady() ? GetPrimitive() : nullptr;
    nn::gfx::NvnCommandBuffer command(*pCmd);

    if (IsSorted()) {
        const s32 instanceCount = ModifyInstanceCount(1, info);
        SortRuns runs{};
        runs.pBuffer = info.pSortRunStorage->pBuffer;
        runs.liveCount = live;
        runs.capacity = static_cast<u32>(info.pSortRunStorage->sizeBytes >> 3);
        runs.stride = 1;
        s32 count = 0;
        SortParticles(runs, &count, info, CallSort);
        const auto* pEntries = reinterpret_cast<const SortRunEntry*>(info.pSortRunStorage->pBuffer);
        for (s32 i = 0; i < count; ++i) {
            DrawPrimitive(&command, pOverride, pPrimitive, instanceCount,
                          static_cast<s32>(pEntries[i].index * static_cast<u32>(instanceCount)), info);
        }
    } else {
        DrawPrimitive(&command, pOverride, pPrimitive, ModifyInstanceCount(live, info), 0, info);
    }
    return true;
}

void Renderer::Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    const RendererKind kind = GetRendererKind(*m_pResource);
    if (kind == RendererKind::Other) return;
    if (kind == RendererKind::Particle) {
        static_cast<ParticleRenderer&>(*this).DrawParticles(pCmd, info);
        return;
    }
    if (!SetupDraw(pCmd, info)) return;
    void* pNvnCommands = pCmd->GetNativeCommandBuffer();
    switch (kind) {
        case RendererKind::StripeA: reinterpret_cast<const StripeARenderer&>(*this).Draw(pNvnCommands, info); break;
        case RendererKind::StripeB: reinterpret_cast<const StripeBRenderer&>(*this).Draw(pNvnCommands, info); break;
        case RendererKind::StripeC: reinterpret_cast<const StripeCRenderer&>(*this).Draw(pNvnCommands, info); break;
        case RendererKind::RadialBlur: {
            nn::gfx::NvnCommandBuffer command(*pCmd);
            gsys::DrawVfxRadialBlur(*this, &command, info);
            break;
        }
        default: break;   // (a volume's draw is its set-up)
    }
}

}  // namespace nn::vfx
