#include "nn/vfx/vfx_Renderer.h"

#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {
namespace {

constexpr u64 kInvalidDescriptor = ~0ull;

u64 ModuleListCount(const ModuleList& list) {
    return static_cast<u64>(static_cast<s64>(list.count));
}

void BindCachedTexturePair(nn::gfx::CommandBuffer* pCmd, u64* pTexture, u64* pSampler, const s8 slots[2], s8 s0, s8 s1,
                           u64& cacheId, u32& cacheS0, u32& cacheS1) {
    u64 t = *pTexture;
    u64 s = *pSampler;
    u8 s1Byte = static_cast<u8>(s1);
    if (s0 >= 0 && t != kInvalidDescriptor && s != kInvalidDescriptor) {
        pCmd->SetTextureAndSampler(s0, nn::gfx::ShaderStage_Vertex, nn::gfx::DescriptorSlot(t),
                                   nn::gfx::DescriptorSlot(s));
        t = *pTexture;
        s = *pSampler;
        s1Byte = static_cast<u8>(slots[1]);
    }
    if ((s1Byte & 0x80u) == 0 && t != kInvalidDescriptor && s != kInvalidDescriptor) {
        pCmd->SetTextureAndSampler(static_cast<s32>(s1Byte), nn::gfx::ShaderStage_Pixel, nn::gfx::DescriptorSlot(t),
                                   nn::gfx::DescriptorSlot(s));
        t = *pTexture;
    }
    cacheId = t;
    cacheS0 = static_cast<u32>(static_cast<s32>(s0));
    cacheS1 = static_cast<u32>(static_cast<s32>(s1));
}

void BindCallbackTexturePair(TextureBindCallback fn, nn::gfx::CommandBuffer* pCmd, const u64* pTexture,
                             const u64* pSampler, s8 s0, const s8 slots[2], TextureBindArgs& args) {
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

}  // namespace

void ParticleResource::Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    BindParticleResource(this, pCmd, pRenderer, info);
}

void Renderer::RunModulesPrepare(RenderInfo& info) {
    const ModuleList& l = m_ModuleLists[static_cast<u8>(ModuleSlot::Prepare)];
    for (u64 i = 0, n = ModuleListCount(l); i < n; ++i) {
        m_ppModules[l.pIndices[i]]->OnPrepare(this, info);
    }
}

bool Renderer::RunModulesCheck(RenderInfo& info) {
    const ModuleList& l = m_ModuleLists[static_cast<u8>(ModuleSlot::Check)];
    for (u64 i = 0, n = ModuleListCount(l); i < n; ++i) {
        if (!m_ppModules[l.pIndices[i]]->OnCheck(this, info)) return false;
    }
    return true;
}

bool Renderer::RunModulesCheckCommand(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    const ModuleList& l = m_ModuleLists[static_cast<u8>(ModuleSlot::CheckCommand)];
    for (u64 i = 0, n = ModuleListCount(l); i < n; ++i) {
        if (!m_ppModules[l.pIndices[i]]->OnCheckCommand(pCmd, this, info)) return false;
    }
    return true;
}

void Renderer::RunModulesProgramBind(nn::gfx::CommandBuffer* pCmd, const nn::gfx::Shader* pShader, RenderInfo& info) {
    const ModuleList& l = m_ModuleLists[static_cast<u8>(ModuleSlot::ProgramBind)];
    for (u64 i = 0, n = ModuleListCount(l); i < n; ++i) {
        m_ppModules[l.pIndices[i]]->OnProgramBind(pCmd, this, pShader, info);
    }
}

void Renderer::RunModulesDrawSetup(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    const ModuleList& l = m_ModuleLists[static_cast<u8>(ModuleSlot::DrawSetup)];
    for (u64 i = 0, n = ModuleListCount(l); i < n; ++i) {
        m_ppModules[l.pIndices[i]]->OnDrawSetup(pCmd, this, info);
    }
}

void Renderer::RunModulesAfterDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    const ModuleList& l = m_ModuleLists[static_cast<u8>(ModuleSlot::AfterDraw)];
    for (u64 i = 0, n = ModuleListCount(l); i < n; ++i) {
        m_ppModules[l.pIndices[i]]->OnAfterDraw(pCmd, this, info);
    }
}

Primitive* Renderer::FindPrimitiveOverride(RenderInfo& info) {
    const ModuleList& l = m_ModuleLists[static_cast<u8>(ModuleSlot::PrimitiveOverride)];
    for (u64 i = 0, n = ModuleListCount(l); i < n; ++i) {
        if (Primitive* pPrim = m_ppModules[l.pIndices[i]]->GetPrimitiveOverride(info)) {
            return pPrim;
        }
    }
    return nullptr;
}

s32 Renderer::ModifyInstanceCount(s32 count, RenderInfo& info) {
    const ModuleList& l = m_ModuleLists[static_cast<u8>(ModuleSlot::InstanceCount)];
    for (u64 i = 0, n = ModuleListCount(l); i < n; ++i) {
        count = m_ppModules[l.pIndices[i]]->ModifyInstanceCount(count, info);
    }
    return count;
}

bool Renderer::SetupDraw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    if (!TestBitmap64(&info.methodMask, info.rendererPass)) return false;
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
    u64* const pSamplerAB = &info.head[3];

    const s8 a0 = aSlots[0];
    if (const TextureBindCallback fnA = info.pSystem->GetTextureBindCallbackA()) {
        BindCallbackTexturePair(fnA, pCmd, &info.head[0], pSamplerAB, a0, aSlots, args);
    } else {
        const s8 a1 = aSlots[1];
        if (!(c.textureASlot0 == static_cast<u32>(static_cast<s32>(a0)) &&
              c.textureASlot1 == static_cast<u32>(static_cast<s32>(a1)) && info.head[0] == c.textureAId)) {
            BindCachedTexturePair(pCmd, &info.head[0], pSamplerAB, aSlots, a0, a1, c.textureAId, c.textureASlot0,
                                  c.textureASlot1);
        }
    }

    const TextureBindCallback fnB = info.pSystem->GetTextureBindCallbackB();
    const s8 b0 = bSlots[0];
    if (fnB) {
        BindCallbackTexturePair(fnB, pCmd, &info.head[1], pSamplerAB, b0, bSlots, args);
    } else {
        const s8 b1 = bSlots[1];
        if (!(c.textureBSlot0 == static_cast<u32>(static_cast<s32>(b0)) &&
              c.textureBSlot1 == static_cast<u32>(static_cast<s32>(b1)) && info.head[1] == c.textureBId)) {
            BindCachedTexturePair(pCmd, &info.head[1], pSamplerAB, bSlots, b0, b1, c.textureBId, c.textureBSlot0,
                                  c.textureBSlot1);
        }
    }

    u64 t = info.head[2];
    u64 s = info.head[4];
    if (cSlots[0] >= 0 && t != kInvalidDescriptor && s != kInvalidDescriptor) {
        pCmd->SetTextureAndSampler(cSlots[0], nn::gfx::ShaderStage_Vertex, nn::gfx::DescriptorSlot(t),
                                   nn::gfx::DescriptorSlot(s));
        t = info.head[2];
        s = info.head[4];
    }
    if (cSlots[1] >= 0 && t != kInvalidDescriptor && s != kInvalidDescriptor) {
        pCmd->SetTextureAndSampler(cSlots[1], nn::gfx::ShaderStage_Pixel, nn::gfx::DescriptorSlot(t),
                                   nn::gfx::DescriptorSlot(s));
    }
}

void BindResourceTextures(nn::gfx::CommandBuffer* pCmd, const TextureListEntry* pEntries, s32 count,
                          const s8* const* ppSlotTable) {
    if (count == 0) return;
    const u64 totalBytes = static_cast<u64>(static_cast<s64>(count)) << 6;
    for (u64 done = 0, i = 0; done != totalBytes; done += 0x40, i += 2) {
        const TextureListEntry& e = pEntries[i / 2];
        if (!e.texture.IsValid()) continue;
        const s8* s = *ppSlotTable;
        nn::gfx::DescriptorSlot sampler = e.sampler;
        bool textureValid = true;
        if (s[i] >= 0 && sampler.IsValid()) {
            pCmd->SetTextureAndSampler(s[i], nn::gfx::ShaderStage_Vertex, e.texture, sampler);
            sampler = e.sampler;
            textureValid = e.texture.IsValid();
        }
        if (s[i + 1] >= 0 && textureValid && sampler.IsValid()) {
            pCmd->SetTextureAndSampler(s[i + 1], nn::gfx::ShaderStage_Pixel, e.texture, sampler);
        }
    }
}

void BindParticleResource(const ParticleResource* pRes, nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer,
                          RenderInfo& info) {
    s8 variationIdx = -1;
    nn::util::CopyMemory(&variationIdx, reinterpret_cast<const u8*>(pRes) + 8 + static_cast<s64>(info.variation),
                         sizeof(variationIdx));
    if (variationIdx < 0) return;

    const VariationRecord& rec = pRes->pVariations[variationIdx];
    BindRendererProgram(pCmd, pRenderer, rec.pShader, info);
    if (!BindViewBlock(pCmd, info, rec.viewSlots, pRes->viewBlockAlignment)) return;

    BindRenderState(pCmd, &pRes->blendState, &pRes->depthStencilState, &pRes->rasterizerState);
    BindSystemTextures(pCmd, info, rec.textureASlots, rec.textureBSlots, rec.textureCSlots);
    BindEmitterC14Buffers(pCmd, info, rec, info.drawPass);
    BindResourceTextures(pCmd, rec.pTextures, rec.textureCount, &rec.pTextureSlots);

    const bool isKind1 = info.pEmitter->IsKind1();
    info.pEmitter->GetBuffer288()->BindSlots(pCmd, rec.emitterBlock288, rec.emitterBlock288.kind,
                                             isKind1 ? info.drawPass : 0);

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

    const s32 n = rec.vertexBufferCount;
    if (n == 0) return;
    const VertexBufferBind* pVb = rec.pVertexBuffers;
    for (u64 left = static_cast<u64>(static_cast<s64>(n)) * sizeof(VertexBufferBind); left != 0;
         left -= sizeof(VertexBufferBind), ++pVb) {
        if (pVb->location >= 0) {
            pPrim->BindVertexBuffer(pCmd, static_cast<s32>(pVb->buffer));
        }
    }
}

void ParticleRenderer::SortParticles(SortRuns& runs, s32* pOutCount, RenderInfo& info) {
    if (!pOutCount) return;
    if (!runs.pBuffer || runs.liveCount <= 0 || runs.capacity == 0) {
        *pOutCount = 0;
        return;
    }
    const u32 count = static_cast<u32>(runs.liveCount) < runs.capacity
        ? static_cast<u32>(runs.liveCount)
        : runs.capacity;
    for (u32 i = 0; i < count; ++i) {
        const f32 key = 0.0f;
        nn::util::CopyMemory(runs.pBuffer + static_cast<usize>(i) * 8, &key, sizeof(key));
        nn::util::CopyMemory(runs.pBuffer + static_cast<usize>(i) * 8 + 4, &i, sizeof(i));
    }
    *pOutCount = static_cast<s32>(count);
}

void ParticleRenderer::DrawQuadInstanced(nn::gfx::CommandBuffer* pCmd, s32 instanceCount, s32 baseInstance) {
    if (!pCmd || instanceCount <= 0) return;
    pCmd->DrawIndexed(
        nn::gfx::PrimitiveTopology_TriangleStrip,
        nn::gfx::IndexFormat_Uint16,
        nn::gfx::GpuAddress{},
        4,
        instanceCount,
        0,
        baseInstance);
}

void ParticleRenderer::Draw(nn::gfx::CommandBuffer* pCmd, RenderInfo& info) {
    Emitter* pEm = info.pEmitter;
    const s32 kind = pEm->GetKind();
    if (kind != 1 && kind != 2 && kind != 3) return;
    const s32 live = pEm->GetLiveCount();
    if (live == 0) return;
    if (!SetupDraw(pCmd, info)) return;

    Primitive* pPrim = FindPrimitiveOverride(info);
    if (!pPrim) pPrim = m_pPrimitive;

    if (m_pSortEnabled && *m_pSortEnabled != 0) {
        const s32 k = ModifyInstanceCount(1, info);
        u8* runBuf = nullptr;
        u64 runBytes = 0;
        if (info.pSortRunStorage) {
            nn::util::CopyMemory(&runBuf, info.pSortRunStorage, sizeof(runBuf));
            nn::util::CopyMemory(&runBytes, info.pSortRunStorage + 8, sizeof(runBytes));
        }

        SortRuns runs{};
        runs.pBuffer = runBuf;
        runs.liveCount = live;
        runs.capacity = static_cast<u32>(runBytes >> 3);
        runs.stride = 1;

        s32 count = 0;
        SortParticles(runs, &count, info);
        if (count >= 1) {
            const u8* pEntry = runBuf + 4;
            for (s64 i = 0; i < static_cast<s64>(count); ++i, pEntry += 8) {
                u32 idx = 0;
                nn::util::CopyMemory(&idx, pEntry, sizeof(idx));
                const s32 base = static_cast<s32>(idx * static_cast<u32>(k));
                if (!pPrim || !m_pMeshReady || *m_pMeshReady == 0) {
                    DrawQuadInstanced(pCmd, k, base);
                } else {
                    pPrim->DrawInstanced(pCmd, k, base);
                }
            }
        }
    } else {
        const s32 n = ModifyInstanceCount(live, info);
        if (pPrim && m_pMeshReady && *m_pMeshReady != 0) {
            pPrim->DrawInstanced(pCmd, n, 0);
        } else {
            DrawQuadInstanced(pCmd, n, 0);
        }
    }
    AfterDraw(pCmd, info);
}

}  // namespace nn::vfx
