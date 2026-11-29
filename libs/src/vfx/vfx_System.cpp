#include "nn/vfx/vfx_System.h"

#include "nn/util/util_Memory.h"

namespace nn::vfx {
namespace {

constexpr f32 kAlphaEpsilon = 0x1p-23f;

f32 AbsFloat(f32 x) {
    u32 bits = 0;
    nn::util::CopyMemory(&bits, &x, sizeof(bits));
    bits &= 0x7fffffffu;
    f32 out = 0.0f;
    nn::util::CopyMemory(&out, &bits, sizeof(out));
    return out;
}

s32 CeilToInt32(f32 x) {
    if (x != x) return 0;
    const f64 d = static_cast<f64>(x);
    if (d >= 2147483647.0) return 0x7fffffff;
    if (d <= -2147483648.0) return static_cast<s32>(0x80000000u);
    const s32 i = static_cast<s32>(d);
    return (static_cast<f64>(i) < d) ? (i + 1) : i;
}

void BindComputeRingBuffer(nn::gfx::CommandBuffer* pCmd, const TemporaryBuffer* pBuf, const BufferSlots& slots,
                           s32 copy) {
    if (slots.vertexSlot < 0) return;
    if (slots.kind == BufferKind_Storage) {
        pBuf->BindStorageBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Compute, copy);
    } else if (slots.kind == BufferKind_Uniform) {
        pBuf->BindConstantBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Compute, copy);
    }
}

void BindComputeEmitterBuffer(nn::gfx::CommandBuffer* pCmd, const EmitterBuffer* pBuf, const BufferSlots& slots,
                              s32 copy) {
    if (slots.vertexSlot < 0) return;
    if (slots.kind == BufferKind_Storage) {
        pBuf->BindStorageBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Compute, copy);
    } else if (slots.kind == BufferKind_Uniform) {
        pBuf->BindConstantBuffer(pCmd, slots.vertexSlot, nn::gfx::ShaderStage_Compute, copy);
    }
}

void BindComputeEmitterBlock(nn::gfx::CommandBuffer* pCmd, const EmitterBlock* pBlock, const BufferSlots& slots,
                             s32 copy) {
    if (slots.vertexSlot < 0) return;
    if (slots.kind != BufferKind_Uniform && slots.kind != BufferKind_Storage) return;

    const auto* pRaw = reinterpret_cast<const u8*>(pBlock);
    u64 base = 0;
    u64 extra = 0;
    u64 stride = 0;
    nn::util::CopyMemory(&base, pRaw + 0x20, sizeof(base));
    nn::util::CopyMemory(&extra, pRaw + 0x28, sizeof(extra));
    nn::util::CopyMemory(&stride, pRaw + 0x30, sizeof(stride));

    const u64 offset = (copy > 0) ? (stride * static_cast<u64>(static_cast<u32>(copy))) : 0u;
    const nn::gfx::GpuAddress addr(base + offset, extra);
    if (slots.kind == BufferKind_Uniform) {
        pCmd->SetConstantBuffer(slots.vertexSlot, nn::gfx::ShaderStage_Compute, addr, EmitterBlock::BlockSize);
    } else {
        pCmd->SetUnorderedAccessBuffer(slots.vertexSlot, nn::gfx::ShaderStage_Compute, addr, EmitterBlock::BlockSize);
    }
}

}  // namespace

CallbackDrawArgs System::BuildCallbackDrawArgs(const RenderInfo& info) {
    CallbackDrawArgs a;
    nn::util::FillMemory(&a, 0, sizeof(a));
    nn::util::CopyMemory(a.head, info.head, sizeof(a.head));
    a.pView = info.pView;
    a.pSystem = info.pSystem;
    a.pEmitterSet = info.pEmitterSet;
    a.pEmitter = info.pEmitter;
    a.pCamera = info.pCamera;
    a.cacheViewHash = info.cache.viewHash;
    a.methodMask = info.methodMask;
    a.drawPass = info.drawPass;
    nn::util::CopyMemory(a.cacheViewSlots, &info.cache.viewSlot0, 8);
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
        const s32 p = args.rendererPass;
        const s32 q = p < 0 ? p + 0x3f : p;
        const auto* pWords = reinterpret_cast<const u64*>(&c.passMask);
        const u64 word = pWords[q >> 6];
        if (((word >> (static_cast<u32>(p) & 63u)) & 1u) != 0) {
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
    const u64 bit = 1ull << (static_cast<u32>(info.rendererPass % 64) & 63u);
    for (CallbackObject* pObj : m_PassBind) {
        pObj->OnPassBind(pCmd, pRenderer, info.drawPass, bit, args);
    }
}

void System::InvokeComputeBind(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info) {
    for (CallbackObject* pObj : m_ComputeBind) {
        pObj->OnComputeBind(pCmd, pEmitter, info);
    }
}

void System::InvokeComputePost(nn::gfx::CommandBuffer* pCmd, Emitter* pEmitter, ComputeInfo& info) {
    for (CallbackObject* pObj : m_ComputePost) {
        pObj->OnComputePost(pCmd, pEmitter, info);
    }
}

bool EmitterOwner::BindComputeProgram(nn::gfx::CommandBuffer* pCmd, Emitter*, ComputeInfo&) const {
    return pCmd != nullptr && IsReady();
}

void EmitterSet::Draw(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, MethodInfo& mi, s32 core) {
    if ((m_Hidden & 1u) != 0) return;
    if ((m_Stopped & 1u) != 0) return;
    if (m_OwnerGated == 1) {
        if (!m_pOwner || !m_pOwner->IsReady()) return;
    }
    if (AbsFloat(m_Alpha) <= kAlphaEpsilon) return;

    System* pSys = mi.pSystem;
    EmitterSetInfo ei;
    nn::util::FillMemory(&ei, 0, sizeof(ei));
    nn::util::CopyMemory(ei.head, &mi, sizeof(ei.head));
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
    nn::util::CopyMemory(emi.head, &mi, sizeof(emi.head));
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
    nn::util::CopyMemory(ri.head, emi.head, sizeof(ri.head));
    ri.methodMask = emi.methodMask;
    ri.pView = emi.pView;
    ri.pSystem = emi.pSystem;
    ri.pEmitterSet = emi.pEmitterSet;
    ri.pEmitter = this;
    ri.emitter1f8 = reinterpret_cast<uptr>(this) + 0x1f8;
    ri.emitter970 = reinterpret_cast<uptr>(this) + 0x970;
    ri.emitter988 = reinterpret_cast<uptr>(this) + 0x988;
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

void Emitter::DispatchComputeGroups(nn::gfx::CommandBuffer* pCmd, s32 groupCountX, s32 groupCountY, s32 groupCountZ) {
    (void)pCmd;
    (void)groupCountX;
    (void)groupCountY;
    (void)groupCountZ;
}

void Emitter::DispatchCompute(nn::gfx::CommandBuffer* pCmd, ComputeInfo& info) {
    if (m_ComputeEmitCount <= 0.0f) return;
    if ((m_ComputeMask & info.methodMask) == 0) return;

    if (m_pOwner && m_pOwner->BindComputeProgram(pCmd, this, info)) {
        BindComputeRingBuffer(pCmd, &m_pOwner->buffer, m_pOwner->computeRingSlots, 0);
        BindComputeEmitterBuffer(pCmd, &m_EmitterBuffer, m_pOwner->computeEmitterSlots, info.copy);
        BindComputeEmitterBlock(pCmd, &m_EmitterBlock4f0, m_pOwner->computeBlockSlots, info.copy);
        BindComputeEmitterBuffer(pCmd, &m_Buffer288, m_pOwner->computeBuffer288Slots, 0);

        if (info.pSystem->HasComputeBindCallbacks()) {
            info.pSystem->InvokeComputeBind(pCmd, this, info);
        }

        for (s64 i = 0; i < static_cast<s64>(m_ComputeModuleCount); ++i) {
            const u8 k = m_pComputeModuleIndices[i];
            m_ppModules[k]->OnCompute(pCmd, info);
        }

        for (s64 i = 0; i < static_cast<s64>(m_ComputeRendererCount); ++i) {
            const u8 k = m_pComputeRendererIndices[i];
            m_ppRenderers[k]->OnComputePre(pCmd, info);
            m_ppRenderers[k]->OnComputePost(pCmd, info);
        }

        if (info.pSystem->HasComputeProgramCallbacks() && info.pSystem->HasComputeBindCallbacks()) {
            info.pSystem->InvokeComputeBind(pCmd, this, info);
        }

        const f32 n = static_cast<f32>(m_ComputeParticleCount);
        const f32 g = static_cast<f32>(m_pOwner->computeGroupSize);
        DispatchComputeGroups(pCmd, CeilToInt32(n / g), 1, 1);
    }

    if (info.pSystem->HasComputePostCallbacks()) {
        info.pSystem->InvokeComputePost(pCmd, this, info);
    }
    const f32 nextCounter = m_ComputeCounterE8;
    m_ComputeEmitCount = 0.0f;
    m_ComputeCounterE0 = nextCounter;
}

void System::DispatchComputePass(nn::gfx::CommandBuffer* pCmd, s32 program, s32 copy, u64 methodMask,
                                 const ComputeView& view, s32 core) {
    ComputeInfo info;
    nn::util::FillMemory(&info, 0, sizeof(info));
    info.head[0] = m_pCoreSlot900[core];
    info.head[1] = m_pCoreTexture918[core];
    info.head[2] = m_Value8a8;
    info.head[3] = m_Value8b0;
    info.head[4] = m_Value8b8;
    info.methodMask = methodMask;
    info.pView = view.pView;
    info.pSystem = this;
    info.pCamera = view.pCamera;
    info.core = core;
    info.program = program;
    info.copy = copy;
    info.cacheViewHash = 0;
    info.cacheViewSlot0 = -1;
    info.bufferSlot = static_cast<u32>(m_BufferSlot);
    info.pCoreRingBuffer = m_pCoreRingBuffers + static_cast<s64>(core) * 0x1d0;

    const auto* pCursorTable = reinterpret_cast<const u8*>(m_ppCoreCursors);
    u64* pCoreEntry = nullptr;
    nn::util::CopyMemory(&pCoreEntry, pCursorTable + static_cast<s64>(core) * 0x18, sizeof(pCoreEntry));
    info.pCoreCursor = pCoreEntry + static_cast<s64>(m_BufferSlot);
    info.reserved80 = 0;

    const s64 groups = m_ComputeGroupCount;
    if (groups == 0) return;

    for (s64 k = 0; k < groups; ++k) {
        if (m_pComputeCounts[k] < 1) continue;
        for (s64 j = 0; j < static_cast<s64>(m_pComputeCounts[k]); ++j) {
            Emitter* pEm = m_pComputeGroups[k].ppEmitters[j];
            if (!pEm->IsComputeActive()) continue;

            for (CallbackObject* pObj : m_ComputeBegin) {
                pObj->OnComputeBegin(pCmd, pEm, info);
            }
            if (m_ComputeCheck.IsPresent()) {
                bool all = true;
                for (CallbackObject* pObj : m_ComputeCheck) {
                    all = pObj->OnComputeCheck(pCmd, pEm, info) && all;
                }
                if (all) continue;
            }
            if (pEm->IsKind2()) {
                pEm->DispatchCompute(pCmd, info);
            }
            for (CallbackObject* pObj : m_ComputeEnd) {
                pObj->OnComputeEnd(pCmd, pEm, info);
            }
        }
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
    mi.coreSlot = m_pCoreSlot900[core];
    mi.coreTexture = m_pCoreTexture918[core];
    mi.value8a8 = m_Value8a8;
    mi.value8b0 = m_Value8b0;
    mi.value8b8 = m_Value8b8;
    mi.pView = ctx.pView;
    mi.pSystem = this;
    mi.pCamera = ctx.pCamera;
    mi.variation = ctx.variation;
    mi.pCoreRingBuffer = reinterpret_cast<TemporaryBuffer*>(m_pCoreRingBuffers + static_cast<s64>(core) * 0x1d0);
    mi.pCoreCursor = m_ppCoreCursors[static_cast<s64>(core) * 3] + m_BufferSlot;
    mi.bufferSlot = static_cast<u32>(m_BufferSlot);
    mi.pSortRunStorage = m_pCoreSortRunStorage + static_cast<s64>(core) * 0x10;

    for (usize i = 0;; ++i) {
        DrawEntryVector* pList = m_pDrawLists[core].pEntries;
        if (i >= pList->size()) return;
        pList->pBegin[i].pEmitterSet->Draw(pCmd, pass, methodMask, mi, core);
    }
}

}  // namespace nn::vfx
