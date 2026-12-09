// The renderers' binds and draws. Of the game's renderer modules two do something in a draw: one makes a mesh, one changes the
// number of instances.
#include "nn/vfx/vfx_Renderer.h"

#include <cstdlib>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_VfxCallback.h"
#include "gsys/gsys_VfxMeshRenderer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_DrawModule.h"
#include "nn/vfx/vfx_System.h"
#include "nn/gfx/gfx_Enum.h"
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

    BindRenderState(pCmd, &pRes->states.blendState, &pRes->states.depthStencilState, &pRes->states.rasterizerState);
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

// vfx_renderer_program_bind: the program, then the draw modules' and the callbacks' program binds
void BindProgram(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, const nn::gfx::Shader* pProgram, RenderInfo& info) {
    constexpr u32 kAllStages = 0x1ff;
    nn::gfx::CommandBuffer command = nn::gfx::CommandBuffer::Wrap(*pCmd);
    command.SetShader(pProgram, kAllStages);
    pRenderer->ProgramBindModules(pCmd, pProgram, info);
    System& system = *info.pSystem;
    if (!system.HasProgramBindCallbacks()) return;
    // vfx_callback_program_bind: each object's two binds, the second with the draw's arguments
    for (CallbackObject* pObj : system.ProgramBindCallbacksRef()) {
        pObj->OnProgramBind(pCmd, pRenderer, const_cast<nn::gfx::Shader*>(pProgram), info);
        CallbackDrawArgs args = System::BuildCallbackDrawArgs(info);
        pObj->OnProgramBindArgs(pCmd, pRenderer, const_cast<nn::gfx::Shader*>(pProgram), args);
    }
}

// f_802fd740 / f_802fd370
void MeshResource::Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) const {
    nn::gfx::CommandBuffer command = nn::gfx::CommandBuffer::Wrap(*pCmd);
    gsys::BindVfxMeshResource(*this, pRenderer->FindModulePrimitive(info), &command, info);
}

void BindVertexBuffers(nn::gfx::CommandBuffer* pCmd, const VariationRecord& variation, const Primitive* pPrimitive,
                       const RenderInfo& info) {
    if (pPrimitive == nullptr || variation.vertexAttributes.isSetUp != 1) return;
    PrimitiveDrawInfo primitiveInfo;
    SetupPrimitiveDrawInfo(&primitiveInfo, info);
    for (s32 i = 0; i < variation.vertexAttributes.count; ++i) {
        const nn::gfx::VertexAttributeStateInfo& attribute = variation.vertexAttributes.pItems[i];
        if (attribute.location < 0) continue;
        pPrimitive->BindVertexBuffer(pCmd, attribute.bufferIndex, primitiveInfo);
    }
}

void DrawPrimitive(nn::gfx::CommandBuffer* pCmd, const Primitive* pPrimitive, s32 instanceCount, s32 baseInstance,
                   const RenderInfo& info) {
    engine::CountVfx(engine::VfxCount::ParticlesDrawn, instanceCount,
                     info.pEmitterSet != nullptr ? info.pEmitterSet->GetName() : nullptr);
    if (pPrimitive != nullptr) {
        PrimitiveDrawInfo primitiveInfo;
        SetupPrimitiveDrawInfo(&primitiveInfo, info);
        pPrimitive->DrawInstanced(pCmd, instanceCount, baseInstance, primitiveInfo);
    } else {
        constexpr s32 kQuadVertexCount = 4;
        pCmd->Draw(nn::gfx::PrimitiveTopology_TriangleStrip, kQuadVertexCount, 0, instanceCount, baseInstance);
    }
}

Primitive* Renderer::FindModulePrimitive(RenderInfo& info) const {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::PrimitiveOverride)]) {
        if (Primitive* pPrimitive = m_ppModules[index]->FindPrimitive(info)) return pPrimitive;
    }
    return nullptr;
}

// vfx_renderer_after_draw
void Renderer::AfterDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    AfterDrawModules(pCmd, info);
    // vfx_callback_renderer_post
    for (CallbackObject* pObj : info.pSystem->RendererPostCallbacksRef()) pObj->OnRendererPost(pCmd, this, info);
}

void Renderer::ComputeModules(nn::gfx::CommandBuffer* pCmd, ComputeInfo& info) {
    for (const u8 index : m_ModuleLists[4]) m_ppModules[index]->OnCompute(pCmd, info);
}

void Renderer::PrepareModules(RenderInfo& info) {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::Prepare)]) m_ppModules[index]->OnPrepare(this, info);
}

bool Renderer::CheckModules(RenderInfo& info) {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::Check)]) {
        if (!m_ppModules[index]->Check(this, info)) return false;
    }
    return true;
}

bool Renderer::CheckCommandModules(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::CheckCommand)]) {
        if (!m_ppModules[index]->CheckCommand(pCmd, this, info)) return false;
    }
    return true;
}

void Renderer::ProgramBindModules(nn::gfx::CommandBuffer* pCmd, const nn::gfx::Shader* pProgram, RenderInfo& info) {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::ProgramBind)]) {
        m_ppModules[index]->OnProgramBind(pCmd, this, pProgram, info);
    }
}

void Renderer::DrawSetupModules(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::DrawSetup)]) {
        m_ppModules[index]->OnDrawSetup(pCmd, this, info);
    }
}

void Renderer::AfterDrawModules(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::AfterDraw)]) {
        m_ppModules[index]->OnAfterDraw(pCmd, this, info);
    }
}

s32 Renderer::ModifyInstanceCount(s32 count, RenderInfo& info) const {
    for (const u8 index : m_ModuleLists[static_cast<u8>(ModuleSlot::InstanceCount)]) {
        count = m_ppModules[index]->ModifyInstanceCount(count, info);
    }
    return count;
}

bool Renderer::SetupDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (!TestBit64(info.methodMask, info.rendererPass)) return false;
    if (info.pEmitterSet->IsOwnerGated() && (m_pResource == nullptr || !m_pResource->IsReady())) return false;
    m_pResource->Bind(pCmd, this, info);
    DrawSetupModules(pCmd, info);

    System& system = *info.pSystem;
    // vfx_callback_renderer_bind: each object's two binds, the second with the draw's arguments
    for (CallbackObject* pObj : system.RendererBindCallbacksRef()) {
        pObj->OnRendererBind(pCmd, this, info);
        CallbackDrawArgs args = System::BuildCallbackDrawArgs(info);
        pObj->OnRendererBindArgs(pCmd, this, info.drawPass, info.methodMask, args);
    }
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
        // vfx_callback_pass_bind
        CallbackDrawArgs args = System::BuildCallbackDrawArgs(info);
        const u64 bit = 1ull << (static_cast<u32>(info.rendererPass) & 63u);
        for (CallbackObject* pObj : system.PassBindCallbacksRef()) pObj->OnPassBind(pCmd, this, info.drawPass, bit, args);
    }
    return true;
}

void ParticleResource::Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) const {
    const s8 index = variationIndex[info.variation];
    if (index < 0) return;
    const VariationRecord& variation = variations.pItems[index];
    BindProgram(pCmd, pRenderer, variation.pShader, info);
    nn::gfx::CommandBuffer command = nn::gfx::CommandBuffer::Wrap(*pCmd);
    if (!BindParticleState(this, index, &command, info)) return;

    // A module's mesh, else the renderer's own
    const Primitive* pModulePrimitive = pRenderer->FindModulePrimitive(info);
    BindVertexBuffers(&command, variation, pModulePrimitive != nullptr ? pModulePrimitive : pPrimitive, info);
}

bool ParticleRenderer::DrawParticles(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    const Emitter& emitter = *info.pEmitter;
    switch (emitter.GetCalcType()) {
        case EmitterCalcType_Cpu:
        case EmitterCalcType_Compute:
        case EmitterCalcType_Gpu: break;
        default:   // (UnexpectedDefault)
            engine::Fatal("vfx: ParticleRenderer::DrawParticles: an emitter of an unknown calc type");
            std::abort();
    }
    const s32 live = emitter.GetLiveCount();
    if (live == 0 || !SetupDraw(pCmd, info)) return false;

    // A module's mesh, else the renderer's. Without one, or while the mesh is not ready: a quad
    const Primitive* pPrimitive = FindModulePrimitive(info);
    if (pPrimitive == nullptr) pPrimitive = m_pPrimitive;
    nn::gfx::CommandBuffer command = nn::gfx::CommandBuffer::Wrap(*pCmd);
    const auto draw = [&](s32 instanceCount, s32 baseInstance) {
        if (pPrimitive != nullptr && *m_pMeshReady != 0) {
            DrawPrimitive(&command, pPrimitive, instanceCount, baseInstance, info);
        } else {
            DrawPrimitive(&command, nullptr, instanceCount, baseInstance, info);
        }
    };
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
            draw(instanceCount, static_cast<s32>(pEntries[i].index * static_cast<u32>(instanceCount)));
        }
    } else {
        draw(ModifyInstanceCount(live, info), 0);
    }
    AfterDraw(pCmd, info);
    return true;
}

}  // namespace nn::vfx
