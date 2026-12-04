// The effects' draw methods: the list of the sets to draw, and the walk from a set to its renderers. No module of a renderer
// checks or prepares a draw.
#include <algorithm>
#include <cmath>

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/util/util_Memory.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_System.h"
#include "vfx_EngineVirtuals.h"

namespace nn::vfx {
namespace {

constexpr f32 kAlphaEpsilon = 0x1p-23f;

f32 GetDrawKey(DrawKeyFunction pFunction, EmitterSet* pSet, const DrawKeyArgs& args) {
    return engine::CallCode<f32>("vfx_draw_key", reinterpret_cast<void*>(pFunction), pSet, &args);
}

// The game has one callback object, gsys'. Of a draw's callbacks it has these, and those of a renderer's set-up

bool CheckEmitterSet(System& system, EmitterSet& emitterSet, EmitterSetInfo& info) {
    for (s32 i = 0; i < system.EsetCheckCallbacksRef().size(); ++i) {
        if (!gsys::CheckVfxEmitterSet(emitterSet, info)) return false;
    }
    return true;
}

void PrepareRenderer(System& system, Renderer& renderer, RenderInfo& info) {
    for (s32 i = 0; i < system.RendererPrepareCallbacksRef().size(); ++i) gsys::PrepareVfxRenderer(renderer, info);
}

bool CheckRenderer(System& system, Renderer& renderer, RenderInfo& info) {
    for (s32 i = 0; i < system.RendererCheckCallbacksRef().size(); ++i) {
        if (!gsys::CheckVfxRenderer(renderer, info)) return false;
    }
    return true;
}

}  // namespace

DrawEntry& DrawEntryVector::Add(const DrawEntry& entry) {
    if (pEnd == pCapacity) {
        const usize count = size();
        const usize capacity = std::max(2 * static_cast<usize>(pCapacity - pBegin), count + 1);
        auto* pEntries = static_cast<DrawEntry*>(virtuals::Allocate(*pHeap, capacity * sizeof(DrawEntry), alignof(DrawEntry)));
        std::copy(pBegin, pEnd, pEntries);
        if (pBegin != nullptr) virtuals::Free(*pHeap, pBegin);
        pBegin = pEntries;
        pEnd = pEntries + count;
        pCapacity = pEntries + capacity;
    }
    *pEnd = entry;
    return *pEnd++;
}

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

bool System::HasGroupEmitters(s32 group, u64 methodMask) const {
    for (s32 i = 0; i < m_MaskEntryCount; ++i) {
        if ((m_pCoreCalcResults[i].pGroupMasks[group] & methodMask) != 0) {
            return true;
        }
    }
    return false;
}

void System::ResetDrawList(s32 core) {
    m_pDrawLists[core].pEntries->clear();
}

void System::SortDrawList(s32 core) {
    DrawEntryVector* pList = m_pDrawLists[core].pEntries;
    if (pList->empty()) return;
    SortDrawEntries(pList->pBegin, pList->pEnd);
}

void EmitterSet::Draw(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, MethodInfo& mi, s32 core) {
    if ((m_IsInitPending & 1u) != 0) return;
    if ((m_IsFinished & 1u) != 0) return;
    if (m_OwnerGated == 1) {
        if (!m_pOwner || !m_pOwner->IsReady()) return;
    }
    if (std::fabs(m_Color.w) <= kAlphaEpsilon) return;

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

    if (!CheckEmitterSet(*mi.pSystem, *this, ei)) return;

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
            pEm->Draw(pCmd, emi);
        }
    }
    mi.cache = emi.cache;
}

void Emitter::Draw(nn::gfx::CommandBuffer* pCmd, EmitterInfo& emi) {
    if (emi.pEmitterSet->IsOwnerGated()) {
        if (!m_pOwner || !m_pOwner->IsReady()) return;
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
        ri.rendererPass = pR->GetDrawPass();
        if (!pR->HasVariation(ri.variation)) ri.variation = 0;
        PrepareRenderer(*ri.pSystem, *pR, ri);
        if (CheckRenderer(*ri.pSystem, *pR, ri)) pR->Draw(pCmd, ri);
    }
    emi.cache = ri.cache;
}

void System::BuildDrawList(s32 group, u64 methodMask, u64 groupMask, const DrawContext& ctx, s32 core) {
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

        DrawEntry& entry = pList->Add({});
        entry.pEmitterSet = pEset;
        f32 key = 0.0f;
        if (m_pDrawKeyFunction) {
            const DrawKeyArgs args{this, ctx.pView, ctx.pCamera};
            key = GetDrawKey(m_pDrawKeyFunction, pEset, args);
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
