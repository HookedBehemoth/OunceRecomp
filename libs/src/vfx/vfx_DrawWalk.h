#pragma once

// The walk from a draw method to the renderers. Dispatch is the way to the objects' functions: their own here, or the
// engine's when the engine made the objects.
#include <cmath>

#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_System.h"

namespace nn::vfx {

inline constexpr f32 kAlphaEpsilon = 0x1p-23f;

template <typename Dispatch>
void EmitterSet::DrawWith(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, MethodInfo& mi, s32 core) {
    if ((m_IsInitPending & 1u) != 0) return;
    if ((m_IsFinished & 1u) != 0) return;
    if (m_OwnerGated == 1) {
        if (!m_pOwner || !m_pOwner->IsReady()) return;
    }
    if (std::fabs(m_Color.w) <= kAlphaEpsilon) return;

    System* pSys = mi.pSystem;
    EmitterSetInfo ei;
    nn::util::FillMemory(&ei, 0, sizeof(ei));
    ei.textures = mi.textures;
    ei.methodMask = methodMask;
    ei.pView = mi.pView;
    ei.pSystem = mi.pSystem;
    ei.pCamera = mi.pCamera;
    ei.cacheViewHash = mi.cache.viewHash;
    ei.cacheViewSlot0 = mi.cache.viewSlot0;
    ei.cacheViewSlot1 = mi.cache.viewSlot1;
    ei.drawPass = pass;
    ei.core = core;
    ei.zero = 0;
    ei.pCoreRingBuffer = mi.pCoreRingBuffer;
    ei.pCoreCursor = mi.pCoreCursor;
    ei.bufferSlot = mi.bufferSlot;

    if (pSys->HasEmitterSetCheckCallbacks() && !Dispatch::CheckEmitterSet(*mi.pSystem, this, ei)) return;
    if (mi.pSystem->HasEmitterSetBeginCallbacks()) {
        Dispatch::BeginEmitterSet(*mi.pSystem, pCmd, this, ei);
    }

    EmitterInfo emi;
    nn::util::FillMemory(&emi, 0, sizeof(emi));
    emi.textures = mi.textures;
    emi.methodMask = methodMask;
    emi.pView = mi.pView;
    emi.pSystem = mi.pSystem;
    emi.pEmitterSet = this;
    emi.pCamera = mi.pCamera;
    emi.cache = mi.cache;
    emi.core = core;
    emi.drawPass = pass;
    emi.variation = mi.variation;
    emi.pCoreRingBuffer = mi.pCoreRingBuffer;
    emi.pCoreCursor = mi.pCoreCursor;
    emi.bufferSlot = mi.bufferSlot;
    emi.pSortRunStorage = mi.pSortRunStorage;

    if (m_EmitterCount >= 1) {
        for (s64 i = 0; i < static_cast<s64>(m_EmitterCount); ++i) {
            Emitter* pEm = m_ppEmitters[i];
            if (!pEm) break;
            if ((pEm->GetMethodMask() & methodMask) == 0) continue;
            if (mi.pSystem->HasEmitterCheckCallbacks() && !Dispatch::CheckEmitter(*mi.pSystem, pEm, emi)) {
                continue;
            }
            pEm->DrawWith<Dispatch>(pCmd, emi);
        }
    }
    mi.cache = emi.cache;
    if (mi.pSystem->HasEmitterSetEndCallbacks()) {
        Dispatch::EndEmitterSet(*mi.pSystem, pCmd, this, ei);
    }
}

template <typename Dispatch>
void Emitter::DrawWith(nn::gfx::CommandBuffer* pCmd, EmitterInfo& emi) {
    if (emi.pEmitterSet->IsOwnerGated()) {
        if (!m_pOwner || !m_pOwner->IsReady()) return;
    }
    if (emi.pSystem->HasEmitterBeginCallbacks()) {
        Dispatch::BeginEmitter(*emi.pSystem, pCmd, this, emi);
    }

    RenderInfo ri;
    nn::util::FillMemory(&ri, 0, sizeof(ri));
    ri.textures = emi.textures;
    ri.methodMask = emi.methodMask;
    ri.pView = emi.pView;
    ri.pSystem = emi.pSystem;
    ri.pEmitterSet = emi.pEmitterSet;
    ri.pEmitter = this;
    ri.pEmitterField1f8 = &m_AttributeBuffer;
    ri.pEmitterField970 = &m_pLifeSlots;
    ri.pEmitterField988 = &m_pCpuSlots;
    ri.pCamera = emi.pCamera;
    ri.cache = emi.cache;
    ri.drawPass = emi.drawPass;
    ri.core = emi.core;
    ri.rendererPass = -1;
    ri.variation = 0;
    ri.pCoreRingBuffer = emi.pCoreRingBuffer;
    ri.pCoreCursor = emi.pCoreCursor;
    ri.bufferSlot = emi.bufferSlot;
    ri.pSortRunStorage = emi.pSortRunStorage;

    for (s32 i = 0; i < m_RendererCount; ++i) {
        Renderer* pR = m_ppRenderers[i];
        ri.variation = static_cast<s32>(emi.variation);
        ri.rendererPass = Dispatch::GetDrawPass(pR);
        if (!Dispatch::HasVariation(pR, ri.variation)) ri.variation = 0;
        Dispatch::PrepareModules(pR, ri);
        if (ri.pSystem->HasRendererPrepareCallbacks()) {
            Dispatch::PrepareRenderer(*ri.pSystem, pR, ri);
        }
        if (!Dispatch::CheckModules(pR, ri)) continue;
        if (ri.pSystem->HasRendererCheckCallbacks() && !Dispatch::CheckRenderer(*ri.pSystem, pR, ri)) {
            continue;
        }
        if (!Dispatch::CheckModulesCommand(pCmd, pR, ri)) continue;
        if (ri.pSystem->HasRendererCheckCmdCallbacks() &&
            !Dispatch::CheckRendererCommand(*ri.pSystem, pCmd, pR, ri)) {
            continue;
        }
        Dispatch::DrawRenderer(pCmd, pR, ri);
    }
    emi.cache = ri.cache;
    if (emi.pSystem->HasEmitterEndCallbacks()) {
        Dispatch::EndEmitter(*emi.pSystem, pCmd, this, emi);
    }
}

template <typename Dispatch>
void System::BuildDrawListWith(s32 group, u64 methodMask, u64 groupMask, const DrawContext& ctx, s32 core) {
    const GroupRange& range = m_pGroupRanges[group];
    if (range.begin >= range.end) return;

    const GroupEsets& groupEsets = m_pGroupEsets[group];
    DrawEntryVector* pList = m_pDrawLists[core].pEntries;
    const ViewParam* pView = ctx.pView;

    for (s32 i = range.begin; i < range.end; ++i) {
        EmitterSet* pEset = groupEsets.ppEmitterSets[i];
        if (!pEset || !pEset->IsAlive() || pEset->IsFinished()) continue;
        if ((pEset->GetGroupMask() & groupMask) == 0) continue;
        if ((pEset->GetMethodMask() & methodMask) == 0) continue;
        if (pEset->GetHandle() != -1) continue;

        DrawEntry& entry = Dispatch::AddDrawEntry(*pList);
        entry.pEmitterSet = pEset;
        f32 key = 0.0f;
        if (m_pDrawKeyFunction) {
            const DrawKeyArgs args{this, ctx.pView, ctx.pCamera};
            key = Dispatch::GetDrawKey(m_pDrawKeyFunction, pEset, args);
        } else {
            const f32* pAxis = pEset->GetSortAxis();
            // (the view's column 2, its w the offset)
            const nn::util::Float4& axis = pView->view.c[2];
            const f32 dot = pAxis[0] * axis.x + pAxis[1] * axis.y + pAxis[2] * axis.z + pAxis[3] * 0.0f;
            const f32 dist = dot + axis.w + pEset->GetSortOffset() + pEset->GetSortBias();
            key = dist > 0.0f ? 0.0f : dist;
        }

        entry.key = key;
        entry.zero = 0;
    }
}

template <typename Dispatch>
void System::DrawMethodWith(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, const DrawContext& ctx, s32 core) {
    MethodInfo mi{};
    mi.textures.textureA = m_pCoreTexturesA[core];
    mi.textures.textureB = m_pCoreTexturesB[core];
    mi.textures.textureC = m_TextureC;
    mi.textures.samplerAB = m_SamplerAB;
    mi.textures.samplerC = m_SamplerC;
    mi.pView = ctx.pView;
    mi.pSystem = this;
    mi.pCamera = ctx.pCamera;
    mi.variation = ctx.variation;
    mi.pCoreRingBuffer = &m_pCoreRingBuffers[core].buffer;
    mi.pCoreCursor = m_pCoreCursors[core].pCursors + m_BufferSlot;
    mi.bufferSlot = static_cast<u32>(m_BufferSlot);
    mi.pSortRunStorage = &m_pCoreSortRunStorage[core];

    for (usize i = 0;; ++i) {
        DrawEntryVector* pList = m_pDrawLists[core].pEntries;
        if (i >= pList->size()) return;
        pList->pBegin[i].pEmitterSet->DrawWith<Dispatch>(pCmd, pass, methodMask, mi, core);
    }
}

}  // namespace nn::vfx
