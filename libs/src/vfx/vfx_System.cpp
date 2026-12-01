#include "nn/vfx/vfx_System.h"

#include <cmath>

#include "nn/util/util_Memory.h"

namespace nn::vfx {
namespace {

constexpr f32 kAlphaEpsilon = 0x1p-23f;

}  // namespace

CallbackDrawArgs System::BuildCallbackDrawArgs(const RenderInfo& info) {
    CallbackDrawArgs a;
    nn::util::FillMemory(&a, 0, sizeof(a));
    a.textures = info.textures;
    a.pView = info.pView;
    a.pSystem = info.pSystem;
    a.pEmitterSet = info.pEmitterSet;
    a.pEmitter = info.pEmitter;
    a.pCamera = info.pCamera;
    a.cacheViewHash = info.cache.viewHash;
    a.methodMask = info.methodMask;
    a.drawPass = info.drawPass;
    a.cacheViewSlot0 = info.cache.viewSlot0;
    a.cacheViewSlot1 = info.cache.viewSlot1;
    a.core = info.core;
    a.zero = 0;
    a.pCoreRingBuffer = info.pCoreRingBuffer;
    a.pCoreCursor = info.pCoreCursor;
    a.bufferSlot = info.bufferSlot;
    return a;
}

void System::InvokePassDrawCallbacks(nn::gfx::CommandBuffer* pCmd, PassDrawArgs& args) {
    for (s32 e = 0; e < 0x40; ++e) {
        const PassDrawCallback& c = m_PassDraw[e];
        if (!c.pFunction) continue;
        if (TestBit64(c.passMask, args.rendererPass)) {
            c.pFunction(pCmd, args);
        }
    }
}

bool System::InvokeEmitterSetCheck(EmitterSet* pEmitterSet, EmitterSetInfo& info) {
    for (CallbackObject* pObj : m_EsetCheck) {
        if (!pObj->OnEmitterSetCheck(pEmitterSet, info)) return false;
    }
    return true;
}

bool System::InvokeEmitterCheck(Emitter* pEmitter, EmitterInfo& info) {
    for (CallbackObject* pObj : m_EmitterCheck) {
        if (!pObj->OnEmitterCheck(pEmitter, info)) return false;
    }
    return true;
}

void System::InvokeRendererPrepare(Renderer* pRenderer, RenderInfo& info) {
    for (CallbackObject* pObj : m_RendererPrepare) {
        pObj->OnRendererPrepare(pRenderer, info);
    }
}

bool System::InvokeRendererCheck(Renderer* pRenderer, RenderInfo& info) {
    for (CallbackObject* pObj : m_RendererCheck) {
        if (!pObj->OnRendererCheck(pRenderer, info)) return false;
    }
    return true;
}

bool System::InvokeRendererCheckCommand(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    bool all = true;
    for (CallbackObject* pObj : m_RendererCheckCmd) {
        all = pObj->OnRendererCheckCommand(pCmd, pRenderer, info) && all;
    }
    return all;
}

void System::InvokeProgramBind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, const nn::gfx::Shader* pShader,
                               RenderInfo& info) {
    for (CallbackObject* pObj : m_ProgramBind) {
        pObj->OnProgramBind(pCmd, pRenderer, pShader, info);
        CallbackDrawArgs args = BuildCallbackDrawArgs(info);
        pObj->OnProgramBindArgs(pCmd, pRenderer, pShader, args);
    }
}

void System::InvokeRendererBind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    for (CallbackObject* pObj : m_RendererBind) {
        pObj->OnRendererBind(pCmd, pRenderer, info);
        CallbackDrawArgs args = BuildCallbackDrawArgs(info);
        pObj->OnRendererBindPass(pCmd, pRenderer, info.drawPass, info.methodMask, args);
    }
}

void System::InvokeRendererPost(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    for (CallbackObject* pObj : m_RendererPost) {
        pObj->OnRendererPost(pCmd, pRenderer, info);
    }
}

void System::InvokeEmitterSetBegin(nn::gfx::CommandBuffer* pCmd, EmitterSet* pEmitterSet, EmitterSetInfo& info) {
    for (CallbackObject* pObj : m_EsetBegin) {
        pObj->OnEmitterSetBegin(pCmd, pEmitterSet, info);
    }
}

void System::InvokeEmitterSetEnd(nn::gfx::CommandBuffer* pCmd, EmitterSet* pEmitterSet, EmitterSetInfo& info) {
    for (CallbackObject* pObj : m_EsetEnd) {
        pObj->OnEmitterSetEnd(pCmd, pEmitterSet, info);
    }
}

void System::InvokeEmitterBegin(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info) {
    for (CallbackObject* pObj : m_EmitterBegin) {
        pObj->OnEmitterBegin(pCmd, pEmitter, info);
    }
}

void System::InvokeEmitterEnd(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, EmitterInfo& info) {
    for (CallbackObject* pObj : m_EmitterEnd) {
        pObj->OnEmitterEnd(pCmd, pEmitter, info);
    }
}

void System::InvokePassBind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) {
    CallbackDrawArgs args = BuildCallbackDrawArgs(info);
    const u64 bit = 1ull << (static_cast<u32>(info.rendererPass) & 63u);
    for (CallbackObject* pObj : m_PassBind) {
        pObj->OnPassBind(pCmd, pRenderer, info.drawPass, bit, args);
    }
}

void EmitterSet::Draw(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, MethodInfo& mi, s32 core) {
    if ((m_Hidden & 1u) != 0) return;
    if ((m_Stopped & 1u) != 0) return;
    if (m_OwnerGated == 1) {
        if (!m_pOwner || !m_pOwner->IsReady()) return;
    }
    if (std::fabs(m_Alpha) <= kAlphaEpsilon) return;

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

    if (pSys->HasEmitterSetCheckCallbacks() && !mi.pSystem->InvokeEmitterSetCheck(this, ei)) return;
    if (mi.pSystem->HasEmitterSetBeginCallbacks()) {
        mi.pSystem->InvokeEmitterSetBegin(pCmd, this, ei);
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
            if (mi.pSystem->HasEmitterCheckCallbacks() && !mi.pSystem->InvokeEmitterCheck(pEm, emi)) {
                continue;
            }
            pEm->Draw(pCmd, emi);
        }
    }
    mi.cache = emi.cache;
    if (mi.pSystem->HasEmitterSetEndCallbacks()) {
        mi.pSystem->InvokeEmitterSetEnd(pCmd, this, ei);
    }
}

void Emitter::Draw(nn::gfx::CommandBuffer* pCmd, EmitterInfo& emi) {
    if (emi.pEmitterSet->IsOwnerGated()) {
        if (!m_pOwner || !m_pOwner->IsReady()) return;
    }
    if (emi.pSystem->HasEmitterBeginCallbacks()) {
        emi.pSystem->InvokeEmitterBegin(pCmd, this, emi);
    }

    RenderInfo ri;
    nn::util::FillMemory(&ri, 0, sizeof(ri));
    ri.textures = emi.textures;
    ri.methodMask = emi.methodMask;
    ri.pView = emi.pView;
    ri.pSystem = emi.pSystem;
    ri.pEmitterSet = emi.pEmitterSet;
    ri.pEmitter = this;
    ri.pEmitterField1f8 = m_Field1f8;
    ri.pEmitterField970 = m_Field970;
    ri.pEmitterField988 = m_Field988;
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
        ri.rendererPass = pR->GetDrawPass();
        if (!pR->HasVariation(ri.variation)) ri.variation = 0;
        pR->RunModulesPrepare(ri);
        if (ri.pSystem->HasRendererPrepareCallbacks()) {
            ri.pSystem->InvokeRendererPrepare(pR, ri);
        }
        if (!pR->RunModulesCheck(ri)) continue;
        if (ri.pSystem->HasRendererCheckCallbacks() && !ri.pSystem->InvokeRendererCheck(pR, ri)) {
            continue;
        }
        if (!pR->RunModulesCheckCommand(pCmd, ri)) continue;
        if (ri.pSystem->HasRendererCheckCmdCallbacks() &&
            !ri.pSystem->InvokeRendererCheckCommand(pCmd, pR, ri)) {
            continue;
        }
        pR->Draw(pCmd, ri);
    }
    emi.cache = ri.cache;
    if (emi.pSystem->HasEmitterEndCallbacks()) {
        emi.pSystem->InvokeEmitterEnd(pCmd, this, emi);
    }
}

__attribute__((weak)) void EmplaceDrawEntry(DrawEntryVector& vec, const DrawEntry& entry) {
    if (vec.pEnd < vec.pCapacity) {
        *vec.pEnd = entry;
        ++vec.pEnd;
    }
}

__attribute__((weak)) void SortDrawEntries(DrawEntry* pBegin, DrawEntry* pEnd) {
    for (DrawEntry* pIt = pBegin + 1; pIt < pEnd; ++pIt) {
        const DrawEntry key = *pIt;
        DrawEntry* pPos = pIt;
        while (pPos > pBegin && key.key < (pPos - 1)->key) {
            *pPos = *(pPos - 1);
            --pPos;
        }
        *pPos = key;
    }
}

bool System::HasGroupEmitters(s32 group, u64 methodMask) const {
    for (s32 i = 0; i < m_MaskEntryCount; ++i) {
        if ((m_pMaskEntries[i].pGroupMasks[group] & methodMask) != 0) {
            return true;
        }
    }
    return false;
}

void System::ResetDrawList(s32 core) {
    m_pDrawLists[core].pEntries->clear();
}

void System::BuildDrawList(s32 group, u64 methodMask, u64 groupMask, const DrawContext& ctx, s32 core) {
    const GroupRange& range = m_pGroupRanges[group];
    if (range.begin >= range.end) return;

    const GroupEsets& groupEsets = m_pGroupEsets[group];
    DrawEntryVector* pList = m_pDrawLists[core].pEntries;
    const ViewParam* pView = ctx.pView;

    for (s32 i = range.begin; i < range.end; ++i) {
        EmitterSet* pEset = groupEsets.ppEmitterSets[i];
        if (!pEset || !pEset->IsAlive() || pEset->IsStopped()) continue;
        if ((pEset->GetGroupMask() & groupMask) == 0) continue;
        if ((pEset->GetMethodMask() & methodMask) == 0) continue;
        if (pEset->GetHandle() != -1) continue;

        f32 key = 0.0f;
        if (m_pDrawKeyFunction) {
            const DrawKeyArgs args{this, ctx.pView, ctx.pCamera};
            key = m_pDrawKeyFunction(pEset, args);
        } else {
            const f32* pAxis = pEset->GetSortAxis();
            const f32 dot = pAxis[0] * pView->sortAxis[0] + pAxis[1] * pView->sortAxis[1] +
                            pAxis[2] * pView->sortAxis[2] + pAxis[3] * 0.0f;
            const f32 dist = dot + pView->sortOffset + pEset->GetSortOffset() + pEset->GetSortBias();
            key = dist > 0.0f ? 0.0f : dist;
        }

        EmplaceDrawEntry(*pList, DrawEntry{pEset, key, 0});
    }
}

void System::SortDrawList(s32 core) {
    DrawEntryVector* pList = m_pDrawLists[core].pEntries;
    if (pList->empty()) return;
    SortDrawEntries(pList->pBegin, pList->pEnd);
}

void System::DrawMethod(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, const DrawContext& ctx, s32 core) {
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
        pList->pBegin[i].pEmitterSet->Draw(pCmd, pass, methodMask, mi, core);
    }
}

}  // namespace nn::vfx
