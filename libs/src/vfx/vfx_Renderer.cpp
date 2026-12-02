#include "nn/vfx/vfx_Renderer.h"

#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

struct SortRunEntry {
    f32 key;
    u32 index;
};
static_assert(sizeof(SortRunEntry) == 8);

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

void SetupPrimitiveDrawInfo(PrimitiveDrawInfo* pOut, const RenderInfo& info) {
    pOut->pCamera = info.pCamera;
    pOut->core = info.core;
    pOut->drawPass = info.drawPass;
    pOut->variation = info.variation;
    pOut->pCoreRingBuffer = info.pCoreRingBuffer;
    pOut->pCoreCursor = info.pCoreCursor;
    pOut->bufferSlot = info.bufferSlot;
}

}  // namespace

void ViewParam::InitializeDefaults() {
    nn::util::FillMemory(this, 0, sizeof(*this));
    nearDefault = 0.1f;
    farDefault = 1000.0f;
    fovDefault[0] = 1.57079637f;  // pi / 2
    fovDefault[1] = 1.57079637f;
    reserved038 = 0.0f;
    epsilonDefault = 0.001f;
}

__attribute__((weak)) void ViewParam::Build(s32 /*width*/, s32 /*height*/, const f32 viewCols[4][4],
                                            const f32 /*projCols*/[4][4], f32 nearPlane, f32 farPlane) {
    nearDefault = nearPlane;
    farDefault = farPlane;
    sortAxis[0] = viewCols[0][2];
    sortAxis[1] = viewCols[1][2];
    sortAxis[2] = viewCols[2][2];
    sortOffset = viewCols[3][2];
}

__attribute__((weak)) void ViewParam::Finish(f32 /*scale*/, f32 /*param*/) {}

void ParticleResource::Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    BindParticleResource(this, pCmd, pRenderer, info);
}

void Renderer::RunModulesPrepare(RenderInfo& info) {
    for (u8 idx : m_ModuleLists[static_cast<u8>(ModuleSlot::Prepare)]) {
        m_ppModules[idx]->OnPrepare(this, info);
    }
}

bool Renderer::RunModulesCheck(RenderInfo& info) {
    for (u8 idx : m_ModuleLists[static_cast<u8>(ModuleSlot::Check)]) {
        if (!m_ppModules[idx]->OnCheck(this, info)) return false;
    }
    return true;
}

bool Renderer::RunModulesCheckCommand(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    for (u8 idx : m_ModuleLists[static_cast<u8>(ModuleSlot::CheckCommand)]) {
        if (!m_ppModules[idx]->OnCheckCommand(pCmd, this, info)) return false;
    }
    return true;
}

void Renderer::RunModulesProgramBind(nn::gfx::CommandBuffer* pCmd, const nn::gfx::Shader* pShader, RenderInfo& info) {
    for (u8 idx : m_ModuleLists[static_cast<u8>(ModuleSlot::ProgramBind)]) {
        m_ppModules[idx]->OnProgramBind(pCmd, this, pShader, info);
    }
}

void Renderer::RunModulesDrawSetup(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    for (u8 idx : m_ModuleLists[static_cast<u8>(ModuleSlot::DrawSetup)]) {
        m_ppModules[idx]->OnDrawSetup(pCmd, this, info);
    }
}

void Renderer::RunModulesAfterDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    for (u8 idx : m_ModuleLists[static_cast<u8>(ModuleSlot::AfterDraw)]) {
        m_ppModules[idx]->OnAfterDraw(pCmd, this, info);
    }
}

Primitive* Renderer::FindPrimitiveOverride(RenderInfo& info) {
    for (u8 idx : m_ModuleLists[static_cast<u8>(ModuleSlot::PrimitiveOverride)]) {
        if (Primitive* pPrim = m_ppModules[idx]->GetPrimitiveOverride(info)) {
            return pPrim;
        }
    }
    return nullptr;
}

s32 Renderer::ModifyInstanceCount(s32 count, RenderInfo& info) {
    for (u8 idx : m_ModuleLists[static_cast<u8>(ModuleSlot::InstanceCount)]) {
        count = m_ppModules[idx]->ModifyInstanceCount(count, info);
    }
    return count;
}

bool Renderer::SetupDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (!TestBit64(info.methodMask, info.rendererPass)) return false;
    if (info.pEmitterSet->IsOwnerGated()) {
        if (!m_pResource || !m_pResource->IsReady()) return false;
    }
    if (m_pResource) {
        m_pResource->Bind(pCmd, this, info);
    }
    RunModulesDrawSetup(pCmd, info);
    if (info.pSystem->HasRendererBindCallbacks()) {
        info.pSystem->InvokeRendererBind(pCmd, this, info);
    }
    if (info.pSystem->IsPassDrawEnabled(info.rendererPass)) {
        PassDrawArgs args{
            info.pSystem, info.pEmitterSet, info.pEmitter, this, info.pCamera, info.rendererPass, info.variation,
        };
        info.pSystem->InvokePassDrawCallbacks(pCmd, args);
    }
    if (info.pSystem->HasPassBindCallbacks()) {
        info.pSystem->InvokePassBind(pCmd, this, info);
    }
    return true;
}

void Renderer::AfterDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    RunModulesAfterDraw(pCmd, info);
    if (info.pSystem->HasRendererPostCallbacks()) {
        info.pSystem->InvokeRendererPost(pCmd, this, info);
    }
}

void BindRenderState(nn::gfx::CommandBuffer* pCmd, const nn::gfx::BlendState* pBlend,
                     const nn::gfx::DepthStencilState* pDepth, const nn::gfx::RasterizerState* pRaster) {
    pCmd->SetBlendState(pBlend);
    pCmd->SetDepthStencilState(pDepth);
    pCmd->SetRasterizerState(pRaster);
}

void BindRendererProgram(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, const nn::gfx::Shader* pShader,
                         RenderInfo& info) {
    pCmd->SetShader(pShader, 0x1ffu);
    pRenderer->RunModulesProgramBind(pCmd, pShader, info);
    if (info.pSystem->HasProgramBindCallbacks()) {
        info.pSystem->InvokeProgramBind(pCmd, pRenderer, pShader, info);
    }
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

void BindResourceTextures(nn::gfx::CommandBuffer* pCmd, const TextureListEntry* pEntries, s32 count,
                          const s8* const* ppSlotTable) {
    for (s32 idx = 0; idx < count; ++idx) {
        const TextureListEntry& entry = pEntries[idx];
        if (!entry.texture.IsValid()) continue;
        const s8* pSlots = *ppSlotTable;
        const s8 vertexSlot = pSlots[idx * 2];
        const s8 pixelSlot = pSlots[idx * 2 + 1];
        if (vertexSlot >= 0 && entry.sampler.IsValid()) {
            pCmd->SetTextureAndSampler(vertexSlot, nn::gfx::ShaderStage_Vertex, entry.texture, entry.sampler);
        }
        if (pixelSlot >= 0 && entry.texture.IsValid() && entry.sampler.IsValid()) {
            pCmd->SetTextureAndSampler(pixelSlot, nn::gfx::ShaderStage_Pixel, entry.texture, entry.sampler);
        }
    }
}

void BindParticleResource(const ParticleResource* pRes, nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer,
                          RenderInfo& info) {
    const s8 variationIdx = pRes->variationIndex[info.variation];
    if (variationIdx < 0) return;

    const VariationRecord& rec = pRes->pVariations[variationIdx];
    BindRendererProgram(pCmd, pRenderer, rec.pShader, info);
    if (!BindViewBlock(pCmd, info, rec.viewSlots, pRes->viewBlockAlignment)) return;

    BindRenderState(pCmd, &pRes->blendState, &pRes->depthStencilState, &pRes->rasterizerState);
    BindSystemTextures(pCmd, info, rec.textureASlots, rec.textureBSlots, rec.textureCSlots);
    BindEmitterC14Buffers(pCmd, info, rec, info.drawPass);
    BindResourceTextures(pCmd, rec.pTextures, rec.textureCount, &rec.pTextureSlots);

    const bool isCpu = info.pEmitter->IsCpuEmitter();
    info.pEmitter->GetBuffer288()->BindSlots(pCmd, rec.emitterBlock288, rec.emitterBlock288.kind,
                                             isCpu ? info.drawPass : 0);

    const EmitterBuffer* pParticles = info.pEmitter->GetParticleBuffer();
    const BufferSlots& pb = pRes->pParticleBlocks[variationIdx];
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

    Primitive* pPrim = pRenderer->FindPrimitiveOverride(info);
    if (!pPrim) pPrim = pRes->pPrimitive;
    if (!pPrim) return;
    if (rec.bindVertexBuffers != 1) return;

    PrimitiveDrawInfo primInfo;
    SetupPrimitiveDrawInfo(&primInfo, info);
    for (s32 i = 0; i < rec.vertexBufferCount; ++i) {
        const VertexBufferBind& vb = rec.pVertexBuffers[i];
        if (vb.location >= 0) {
            pPrim->BindVertexBuffer(pCmd, static_cast<s32>(vb.buffer), primInfo);
        }
    }
}

__attribute__((weak)) void ParticleRenderer::SortParticles(SortRuns& runs, s32* pOutCount, RenderInfo& info) {
    if (!pOutCount) return;
    if (!runs.pBuffer || runs.liveCount <= 0 || runs.capacity == 0) {
        *pOutCount = 0;
        return;
    }
    const u32 count = static_cast<u32>(runs.liveCount) < runs.capacity
        ? static_cast<u32>(runs.liveCount)
        : runs.capacity;
    auto* pEntries = reinterpret_cast<SortRunEntry*>(runs.pBuffer);
    for (u32 i = 0; i < count; ++i) {
        pEntries[i] = SortRunEntry{0.0f, i};
    }
    *pOutCount = static_cast<s32>(count);
}

void ParticleRenderer::DrawQuadInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance) {
    pCmd->Draw(
        nn::gfx::PrimitiveTopology_TriangleStrip,
        4,
        0,
        instanceCount,
        baseInstance);
}

void ParticleRenderer::Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    Emitter* pEm = info.pEmitter;
    const EmitterCalcType calcType = pEm->GetCalcType();
    if (calcType != EmitterCalcType_Cpu && calcType != EmitterCalcType_Compute && calcType != EmitterCalcType_Gpu) return;
    const s32 live = pEm->GetLiveCount();
    if (live == 0) return;
    if (!SetupDraw(pCmd, info)) return;

    Primitive* pPrim = FindPrimitiveOverride(info);
    if (!pPrim) pPrim = m_pPrimitive;

    if (m_pSortEnabled && *m_pSortEnabled != 0) {
        const s32 k = ModifyInstanceCount(1, info);
        u8* runBuf = info.pSortRunStorage ? info.pSortRunStorage->pBuffer : nullptr;
        const u64 runBytes = info.pSortRunStorage ? info.pSortRunStorage->sizeBytes : 0;

        SortRuns runs{};
        runs.pBuffer = runBuf;
        runs.liveCount = live;
        runs.capacity = static_cast<u32>(runBytes >> 3);
        runs.stride = 1;

        s32 count = 0;
        SortParticles(runs, &count, info);
        const auto* pEntries = reinterpret_cast<const SortRunEntry*>(runBuf);
        for (s32 i = 0; i < count; ++i) {
            const s32 base = static_cast<s32>(pEntries[i].index * static_cast<u32>(k));
            if (!pPrim || !m_pMeshReady || *m_pMeshReady == 0) {
                DrawQuadInstanced(pCmd, k, base);
            } else {
                PrimitiveDrawInfo primInfo;
                SetupPrimitiveDrawInfo(&primInfo, info);
                pPrim->DrawInstanced(pCmd, k, base, primInfo);
            }
        }
    } else {
        const s32 n = ModifyInstanceCount(live, info);
        if (pPrim && m_pMeshReady && *m_pMeshReady != 0) {
            PrimitiveDrawInfo primInfo;
            SetupPrimitiveDrawInfo(&primInfo, info);
            pPrim->DrawInstanced(pCmd, n, 0, primInfo);
        } else {
            DrawQuadInstanced(pCmd, n, 0);
        }
    }
    AfterDraw(pCmd, info);
}

}  // namespace nn::vfx
