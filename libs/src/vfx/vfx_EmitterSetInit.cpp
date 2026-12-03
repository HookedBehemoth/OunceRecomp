// An effect set's setup (EmitterSet::Init, vfx_eset_init): its values, and its emitters. An emitter that starts later is
// set up when its time comes (EmitterSet::InitPendingEmitters).
#include <algorithm>

#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "vfx_EngineVirtuals.h"

namespace nn::vfx {
namespace {

EmitterSetEventInfo MakeEventInfo(const EmitterSetInitInfo& init) {
    EmitterSetEventInfo info;
    info.pContext = init.pContext;
    info.pCurveFunctions = init.pCurveFunctions;
    info.unk10 = init.unk10;
    info.pSystem = init.pSystem;
    info.unk20 = init.unk28;
    info.groupIndex = init.groupIndex;
    info.unk30 = init.unk38;
    return info;
}

// The earlier of the two emission modules' start frames
s32 CalcStartDelay(const EmitterOwner& owner) {
    const s32* pTime = owner.pTimeBasedStartFrame;
    const s32* pDistance = owner.pDistanceBasedStartFrame;
    if (pTime != nullptr && pDistance != nullptr) return std::min(*pTime, *pDistance);
    if (pTime != nullptr) return *pTime;
    return pDistance != nullptr ? *pDistance : 0;
}

}  // namespace

// The set's own values, and their GPU buffers
bool EmitterSet::InitValues(LinearAllocator& allocator, const EmitterSetInitInfo& init, std::string_view name) {
    if (!m_Attributes.IsEmpty()) {
        const s32 size = m_pOwner->pState->recordSize;
        void* pMemory = allocator.Allocate(static_cast<u64>(size), 0x10);
        if (pMemory == nullptr) return false;
        m_pValueMemory = static_cast<u8*>(pMemory);
        m_ValueMemorySize = static_cast<u64>(size);
        AttributeBufferInitInfo info;
        info.pOwner = this;
        info.pCurveFunctions = init.pCurveFunctions;
        info.unk10 = init.pContext->unk28;
        info.unk18 = init.unk10;
        if (!m_Attributes.InitRecords(allocator, m_pValueMemory, m_ValueMemorySize, m_pOwner->pState->layout, size, info,
                                      1, name)) {
            return false;
        }
    }
    EmitterSetEventInfo event = MakeEventInfo(init);
    if (!init.pSystem->InvokeEmitterSetValuesInit(this, *m_pOwner, event)) return false;
    if (m_Attributes.size != 0) {
        GpuHeap& heap = *init.pContext->pGpuHeap;
        void* pPool = virtuals::GetMemoryPool(heap);
        const u32 poolType = virtuals::GetMemoryPoolType(heap);
        m_Buffer.Init(init.pContext->pDevice, pPool, poolType, m_BufferPoolOffset, m_Attributes.size,
                      init.pSystem->GetBufferCount(), EmitterBufferUsage, name);
    }
    return true;
}

// An emitter's part of the set's memory
void EmitterSet::SetEmitterMemory(EmitterInitInfo& emitterInit, s32 index, u8* pGpuMemory) const {
    const EmitterSlot& slot = m_pEmitterSlots[index];
    emitterInit.pMemory = reinterpret_cast<u8*>(m_ppAllEmitters[index] + 1);
    emitterInit.memorySize = static_cast<u64>(slot.pMemory + slot.memorySize - emitterInit.pMemory);
    emitterInit.pGpuMemory = nullptr;
    emitterInit.gpuMemorySize = 0;
    if (pGpuMemory == nullptr || (slot.hasGpuMemory & 1) == 0) return;
    const s64 offset = slot.gpuOffset - m_EmitterGpuPoolOffset;
    emitterInit.pGpuMemory = pGpuMemory + offset;
    emitterInit.gpuAddress = m_EmitterGpuBuffer.GetBaseAddress();
    emitterInit.gpuAddress.Offset(offset);
    emitterInit.gpuMemorySize = slot.gpuSize;
    emitterInit.gpuOffset = slot.gpuOffset;
}

// Shares out the emitters' GPU memory, and sets up the emitters that start at once
bool EmitterSet::InitEmitterSlots(EmitterInitInfo& emitterInit, std::string_view name) {
    const s32 count = m_pOwner->pState->emitterCount;
    LinearAllocator gpuAllocator;
    u8* pGpuMemory = nullptr;
    if (m_EmitterGpuBuffer.IsValid()) {
        pGpuMemory = static_cast<u8*>(m_EmitterGpuBuffer.GetBuffer().Map());
        if (pGpuMemory == nullptr) return false;
        gpuAllocator.Init(pGpuMemory, m_EmitterGpuBuffer.GetTotalSize());
    }
    for (s32 i = 0; i < count; ++i) {
        const AlignedSize size = m_pOwner->ppEmitterOwners[i]->gpuMemorySize;
        if (size.size == 0) continue;
        const u8* pPart = static_cast<const u8*>(gpuAllocator.Allocate(size.size, size.alignment));
        if (pPart == nullptr) return false;
        m_pEmitterSlots[i].gpuOffset = pPart - pGpuMemory + m_EmitterGpuPoolOffset;
        m_pEmitterSlots[i].gpuSize = size.size;
        m_pEmitterSlots[i].hasGpuMemory = 1;
    }

    m_InitPendingEmitterCount = 0;
    for (s32 i = 0; i < count; ++i) {
        const EmitterOwner& owner = *m_pOwner->ppEmitterOwners[i];
        m_pEmitterSlots[i].startDelay = CalcStartDelay(owner);
        if (m_pEmitterSlots[i].startDelay != 0) {
            ++m_InitPendingEmitterCount;
            continue;
        }
        SetEmitterMemory(emitterInit, i, pGpuMemory);
        if (!m_ppAllEmitters[i]->Init(owner, emitterInit, name)) return false;
    }
    if (m_InitPendingEmitterCount == 0) m_Value4b8 = 0;
    return true;
}

// The sphere the set is culled by, unless the effect file says it has none
bool EmitterSet::FindBounds() {
    const u8* pIsDisabled = nullptr;
    const FindResult result = virtuals::FindBool(*this, &pIsDisabled, "BoundingSphereInfo/IsBoundingDisabled");
    if (result == FindResult::Found) m_ViewCull = *pIsDisabled ^ 1;
    if (result == FindResult::NotFound) m_ViewCull = 0;
    const bool isCulled = result == FindResult::Found ? (*pIsDisabled & 1) == 0 : (m_ViewCull & 1) != 0;
    if (!isCulled) return true;
    const FindResult radiusResult = virtuals::FindFloat(*this, &m_pCullRadius, "BoundingSphereInfo/BoundingRadius");
    const auto* pCentre = reinterpret_cast<const nn::util::Float3*>(m_pCullCentre);
    const FindResult centreResult = virtuals::FindFloat3(*this, &pCentre, "BoundingSphereInfo/BoundingOffset");
    m_pCullCentre = &pCentre->x;
    return radiusResult == FindResult::Found && centreResult == FindResult::Found;
}

bool EmitterSet::Init(EmitterSetCalcInfo& info) {
    System& system = *info.pSystem;
    EmitterSetInitInfo init;
    init.pContext = m_pContext;
    init.pCurveFunctions = info.pCurveFunctions;
    init.unk10 = m_pOwner->unk40;
    init.pSystem = &system;
    init.pCalcedSetBits = m_pCalcedSetBits;
    init.unk28 = m_Value4c0;
    init.groupIndex = m_GroupIndex;
    init.unk38 = m_Value4b8;
    LinearAllocator allocator;
    allocator.Init(m_pSetupMemory, m_SetupMemorySize);
    info.unk28 = m_Value4b8;
    m_pSetupMemory = nullptr;
    m_SetupMemorySize = 0;

    EmitterInitInfo emitterInit;
    emitterInit.event.pContext = init.pContext;
    emitterInit.event.pCurveFunctions = init.pCurveFunctions;
    emitterInit.event.unk10 = init.unk10;
    emitterInit.event.pSystem = &system;
    emitterInit.event.pEmitterSet = this;
    emitterInit.event.unk28 = m_Value4b8;

    const std::string_view name(m_pOwner->pName, m_pOwner->nameLength);
    if (!m_Attributes.InitChannels(allocator, m_pOwner->pState->layout, name)) return false;
    if (!system.InvokeEmitterSetInit(this, *m_pOwner, init)) return false;
    if (!InitValues(allocator, init, name)) return false;
    if (!InitEmitterSlots(emitterInit, name)) return false;
    EmitterSetEventInfo event = MakeEventInfo(init);
    if (!system.InvokeEmitterSetEmittersInit(this, *m_pOwner, event)) return false;
    if (!FindBounds()) return false;
    if (virtuals::FindFloat(*this, &m_pSortOffset, "EmitterSetRenderSettings/SortingOffset") != FindResult::Found) return false;
    EmitterSetEventInfo endEvent = MakeEventInfo(init);
    system.InvokeEmitterSetInitEnd(this, *m_pOwner, endEvent);

    m_DrawOrderCount = m_pOwner->drawOrderCount;
    for (s32 i = 0; i < m_DrawOrderCount; ++i) m_ppDrawOrder[i] = m_ppAllEmitters[m_pOwner->pDrawOrder[i]];
    return true;
}

void EmitterSet::InitPendingEmitters(EmitterSetCalcInfo& info) {
    if (m_InitPendingEmitterCount <= 0) return;
    if (IsFinished() || (m_IsFading & 1) != 0) {
        for (s32 i = 0; i < m_AllEmitterCount; ++i) {
            Emitter& emitter = *m_ppAllEmitters[i];
            if (!emitter.IsSetUp() && !emitter.IsFinished()) emitter.Finish();
        }
        m_InitPendingEmitterCount = 0;
        m_Value4b8 = 0;
        return;
    }

    const auto isDue = [this](s32 i) {
        const Emitter& emitter = *m_ppAllEmitters[i];
        return !emitter.IsSetUp() && !emitter.IsFinished() && static_cast<f32>(m_pEmitterSlots[i].startDelay) <= m_Time;
    };
    s32 first = 0;
    while (first < m_AllEmitterCount && !isDue(first)) ++first;
    if (first >= m_AllEmitterCount) return;

    u8* pGpuMemory = m_EmitterGpuBuffer.IsValid() ? static_cast<u8*>(m_EmitterGpuBuffer.GetBuffer().Map()) : nullptr;
    EmitterInitInfo emitterInit;
    emitterInit.event.pContext = m_pContext;
    emitterInit.event.pCurveFunctions = info.pCurveFunctions;
    emitterInit.event.unk10 = m_pOwner->unk40;
    emitterInit.event.pSystem = info.pSystem;
    emitterInit.event.pEmitterSet = this;
    emitterInit.event.unk28 = m_Value4b8;
    const std::string_view name(m_pOwner->pName, m_pOwner->nameLength);
    for (s32 i = first; i < m_AllEmitterCount; ++i) {
        if (!isDue(i)) continue;
        SetEmitterMemory(emitterInit, i, pGpuMemory);
        if (!m_ppAllEmitters[i]->Init(*m_pOwner->ppEmitterOwners[i], emitterInit, name)) m_ppAllEmitters[i]->Finish();
        --m_InitPendingEmitterCount;
    }
    if (m_InitPendingEmitterCount <= 0) m_Value4b8 = 0;
}

bool System::InvokeEmitterSetInit(EmitterSet* pEmitterSet, const EmitterSetOwner& owner, EmitterSetInitInfo& info) {
    for (CallbackObject* pObj : m_EsetInit) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_EmitterSetInit,
                                                &CallbackObject::OnEmitterSetInit, pEmitterSet, owner, info);
        if (!isGoing) return false;
    }
    return true;
}

bool System::InvokeEmitterSetValuesInit(EmitterSet* pEmitterSet, const EmitterSetOwner& owner,
                                        EmitterSetEventInfo& info) {
    for (CallbackObject* pObj : m_EsetValuesInit) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_EmitterSetValuesInit,
                                                &CallbackObject::OnEmitterSetValuesInit, pEmitterSet, owner, info);
        if (!isGoing) return false;
    }
    return true;
}

bool System::InvokeEmitterSetEmittersInit(EmitterSet* pEmitterSet, const EmitterSetOwner& owner,
                                          EmitterSetEventInfo& info) {
    for (CallbackObject* pObj : m_EsetEmittersInit) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_EmitterSetEmittersInit,
                                                &CallbackObject::OnEmitterSetEmittersInit, pEmitterSet, owner, info);
        if (!isGoing) return false;
    }
    return true;
}

void System::InvokeEmitterSetInitEnd(EmitterSet* pEmitterSet, const EmitterSetOwner& owner, EmitterSetEventInfo& info) {
    for (CallbackObject* pObj : m_EsetInitEnd) {
        virtuals::CallBack(*pObj, virtuals::Callback_EmitterSetInitEnd, 
                          &CallbackObject::OnEmitterSetInitEnd, pEmitterSet, owner, info);
    }
}

}  // namespace nn::vfx
