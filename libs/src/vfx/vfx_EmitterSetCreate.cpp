// How an effect set is made (EmitterSet::Create, vfx_eset_create): one block of CPU memory for itself and its emitters,
// the GPU memory of both, the emitters' objects, and the first values.
#include <algorithm>
#include <iterator>
#include <memory>
#include <new>

#include "nn/gfx/gfx_Buffer.h"
#include "nn/util/util_BitUtil.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "ounce/ounce_Diagnostics.h"

namespace nn::vfx {
namespace {

// The set's own value, else (none of that name) its owner's (f_8126a1a0 ... f_8126aba0: [this+8], then [this+0x10]'s
// same slot)
template <typename T, typename OwnerFind>
FindResult FindSetValue(const ParticleAttributeBuffer& attributes, const EmitterSetOwner* pOwner, T** ppOut,
                        std::string_view name, AttributeType type, OwnerFind ownerFind) {
    const void* pValue = nullptr;
    const FindResult result = attributes.FindValue(&pValue, CalcSetChannelId(name), type, 1);
    if (result == FindResult::Found) *ppOut = static_cast<T*>(const_cast<void*>(pValue));
    if (result != FindResult::NotFound || pOwner == nullptr) return result;
    return (const_cast<EmitterSetOwner*>(pOwner)->*ownerFind)(ppOut, name);
}

template <typename OwnerFind>
FindResult FindSetParticleValue(ParticleAttributeBuffer& attributes, const EmitterSetOwner* pOwner,
                                ParticleAttributeRef* pOut, std::string_view name, AttributeType type,
                                OwnerFind ownerFind) {
    const FindResult result = attributes.FindParticleAttribute(pOut, CalcSetChannelId(name), type);
    if (result != FindResult::NotFound || pOwner == nullptr) return result;
    return (const_cast<EmitterSetOwner*>(pOwner)->*ownerFind)(pOut, name);
}

// A list of count pointers, empty
bool CreateList(Emitter*** pppOut, LinearAllocator& allocator, s32 count) {
    *pppOut = nullptr;
    if (count == 0) return true;
    *pppOut = static_cast<Emitter**>(allocator.Allocate(sizeof(Emitter*) * count, alignof(Emitter*)));
    if (*pppOut == nullptr) return false;
    std::fill_n(*pppOut, count, nullptr);
    return true;
}

}  // namespace

Emitter::Emitter(const EmitterOwner* pOwner)
    : m_pParticleAttributes(&m_AttributeBuffer),
      m_pEmitterValueAttributes(&m_EmitterAttributes),
      m_IsFirstCalc(1),        // f_8125af80: the word at +0x80 is 0x01000001
      m_IsEmissionEnabled(1),
      m_pOwner(pOwner),
      m_ParticleTail(-1),
      m_Duration(3000000.0f) {
    std::fill(std::begin(m_CopyDirtyBegin), std::end(m_CopyDirtyBegin), 0x7fffffff);
    std::fill(std::begin(m_CopyDirtyEnd), std::end(m_CopyDirtyEnd), -1);
    m_AttributeBuffer.dirtyBegin = -1;
    m_AttributeBuffer.dirtyEnd = -1;
    const nn::util::MatrixColumnMajor4x3f identity = [] {
        nn::util::MatrixColumnMajor4x3f m{};
        m.c[0] = {1.0f, 0.0f, 0.0f, 0.0f};
        m.c[1] = {0.0f, 1.0f, 0.0f, 0.0f};
        m.c[2] = {0.0f, 0.0f, 1.0f, 0.0f};
        return m;
    }();
    m_LocalMatrix = identity;
    m_SetMatrix = identity;
    m_PreviousSetMatrix = identity;
}

EmitterSet::EmitterSet()
    : m_pValueAttributes(&m_Attributes),
      m_Index(-1),
      m_GroupIndex(-1),
      m_BufferPoolOffset(-1),
      m_Duration(3000000.0f) {
    std::fill(std::begin(m_Scale), std::end(m_Scale), 1.0f);
    m_UserData = -1;
    m_Value4c8 = 0;
}

FindResult EmitterSet::FindFloat(const f32** ppOut, std::string_view name) {
    return FindSetValue(*m_pValueAttributes, m_pValueOwner, ppOut, name, AttributeType::Float, &ValueSource::FindFloat);
}

FindResult EmitterSet::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return FindSetValue(*m_pValueAttributes, m_pValueOwner, ppOut, name, AttributeType::Float3, &ValueSource::FindFloat3);
}

FindResult EmitterSet::FindInt(const s32** ppOut, std::string_view name) {
    return FindSetValue(*m_pValueAttributes, m_pValueOwner, ppOut, name, AttributeType::Int, &ValueSource::FindInt);
}

FindResult EmitterSet::FindBool(const u8** ppOut, std::string_view name) {
    return FindSetValue(*m_pValueAttributes, m_pValueOwner, ppOut, name, AttributeType::Bool, &ValueSource::FindBool);
}

FindResult EmitterSet::FindWritableFloat(f32** ppOut, std::string_view name) {
    return FindSetValue(*m_pValueAttributes, m_pValueOwner, ppOut, name, AttributeType::Float,
                        &ValueSource::FindWritableFloat);
}

FindResult EmitterSet::FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) {
    return FindSetParticleValue(*m_pValueAttributes, m_pValueOwner, pOut, name, AttributeType::Float,
                                &ValueSource::FindParticleFloat);
}

FindResult EmitterSet::FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) {
    return FindSetParticleValue(*m_pValueAttributes, m_pValueOwner, pOut, name, AttributeType::Int,
                                &ValueSource::FindParticleInt);
}

// The set's lists, and each emitter's part of the memory
bool EmitterSet::CreateLists(const EmitterSetOwner& owner, LinearAllocator& setAllocator, LinearAllocator& allocator) {
    const s32 count = owner.pState->emitterCount;
    m_pEmitterSlots = nullptr;
    if (count != 0) {
        void* pSlots = allocator.Allocate(sizeof(EmitterSlot) * count, alignof(EmitterSlot));
        if (pSlots == nullptr) return false;
        m_pEmitterSlots = static_cast<EmitterSlot*>(pSlots);
        for (s32 i = 0; i < count; ++i) m_pEmitterSlots[i] = {};
    }
    m_EmitterSlotCount = count;
    m_EmitterSlotCapacity = count;
    m_IsEmitterSlotsFreeNeeded = allocator.IsFreeNeeded() ? 1 : 0;
    m_IsEmitterSlotsReady = 1;
    if (!CreateList(&m_ppAllEmitters, allocator, count)) return false;
    m_AllEmitterCount = count;
    m_AllEmitterCapacity = count;
    m_IsEmitterListReady = 1;
    m_IsEmitterListFreeNeeded = allocator.IsFreeNeeded() ? 1 : 0;
    if (!CreateList(&m_ppDrawOrder, allocator, count)) return false;
    m_DrawOrderSize = count;
    m_DrawOrderCapacity = count;
    m_IsDrawOrderReady = 1;
    m_IsDrawOrderFreeNeeded = allocator.IsFreeNeeded() ? 1 : 0;
    if (!CreateList(&m_ppEmitters, allocator, count)) return false;
    m_EmittersSize = count;
    m_EmittersCapacity = count;
    m_IsEmittersReady = 1;
    m_IsEmittersFreeNeeded = allocator.IsFreeNeeded() ? 1 : 0;

    for (s32 i = 0; i < count; ++i) {
        const AlignedSize size = owner.ppEmitterOwners[i]->memorySize;
        m_pEmitterSlots[i].pMemory = static_cast<u8*>(setAllocator.Allocate(size.size, size.alignment));
        if (m_pEmitterSlots[i].pMemory == nullptr) return false;
        m_pEmitterSlots[i].memorySize = size.size;
    }
    return true;
}

// allocator gets what Init shares out
bool EmitterSet::CreateMemory(const EmitterSetOwner& owner, const EmitterSetCreateInfo& info, LinearAllocator& allocator) {
    MemorySizeCounter counter;
    counter.Add(owner.memorySize.size, owner.memorySize.alignment);
    for (s32 i = 0; i < owner.pState->emitterCount; ++i) {
        const AlignedSize size = owner.ppEmitterOwners[i]->memorySize;
        counter.Add(size.size, size.alignment);
    }
    const AlignedSize total = counter.Get();
    if (total.size == 0) return true;
    auto* pMemory = static_cast<u8*>(info.pContext->GetHostSetHeap()->Allocate(total.size, total.alignment));
    if (pMemory == nullptr) return false;
    m_pMemory = pMemory;
    m_MemorySize = total.size;
    LinearAllocator setAllocator;
    setAllocator.Init(pMemory, total.size);
    auto* pSetMemory = static_cast<u8*>(setAllocator.Allocate(owner.memorySize.size, owner.memorySize.alignment));
    if (pSetMemory == nullptr) return false;
    allocator.Init(pSetMemory, owner.memorySize.size);
    return CreateLists(owner, setAllocator, allocator);
}

bool EmitterSet::CreateGpuMemory(const EmitterSetOwner& owner, const EmitterSetCreateInfo& info) {
    const nn::gfx::Device* pDevice = info.pContext->pDevice;
    GpuHeap& heap = *info.pContext->pGpuHeap;
    MemorySizeCounter counter;
    for (s32 i = 0; i < owner.pState->emitterCount; ++i) {
        const AlignedSize size = owner.ppEmitterOwners[i]->gpuMemorySize;
        counter.Add(size.size, size.alignment);
    }
    const AlignedSize total = counter.Get();
    if (total.size != 0) {
        m_EmitterGpuPoolOffset = heap.Allocate(total.size, total.alignment);
        if (m_EmitterGpuPoolOffset < 0) return false;
        nn::gfx::MemoryPool* pPool = heap.GetMemoryPool();
        const u32 poolType = heap.GetMemoryPoolType();
        m_EmitterGpuBuffer.Init(pDevice, pPool, poolType, m_EmitterGpuPoolOffset, total.size, 1, EmitterBufferUsage);
        if (!m_EmitterGpuBuffer.IsValid()) return false;
    }
    const s32 recordSize = owner.pState->recordSize;
    if (recordSize <= 0) return true;
    const u64 alignment = nn::gfx::GetBufferAlignment(pDevice, EmitterBufferUsage);
    const u64 size = nn::util::AlignUp(static_cast<u64>(recordSize), alignment) * info.pSystem->GetBufferCount();
    m_BufferPoolOffset = heap.Allocate(size, alignment);
    return m_BufferPoolOffset >= 0;
}

bool EmitterSet::CreateEmitters(const EmitterSetOwner& owner) {
    for (s32 i = 0; i < owner.pState->emitterCount; ++i) {
        LinearAllocator allocator;
        allocator.Init(m_pEmitterSlots[i].pMemory, m_pEmitterSlots[i].memorySize);
        auto* pEmitter = static_cast<Emitter*>(allocator.Allocate(sizeof(Emitter), alignof(Emitter*) * 2));
        if (pEmitter == nullptr) return false;
        std::construct_at(pEmitter, owner.ppEmitterOwners[i]);
        m_ppAllEmitters[i] = pEmitter;
    }
    return true;
}

void EmitterSet::ResetValues() {
    constexpr nn::util::Float4 Ones{1.0f, 1.0f, 1.0f, 1.0f};
    constexpr nn::util::Float4 UnitScale{1.0f, 1.0f, 1.0f, 0.0f};
    constexpr nn::util::Float4 AxisX{1.0f, 0.0f, 0.0f, 0.0f};
    constexpr nn::util::Float4 AxisY{0.0f, 1.0f, 0.0f, 0.0f};
    constexpr nn::util::Float4 AxisZ{0.0f, 0.0f, 1.0f, 0.0f};
    m_pCullState = nullptr;
    m_SortBias = 0.0f;
    m_Time = 0.0f;
    m_EmissionRateScale = 1.0f;
    m_EmissionIntervalScale = 1.0f;
    m_LifeScale = 1.0f;
    m_OutwardSpeedScale = 1.0f;
    m_DirectionalSpeedScale = 1.0f;
    m_Value3a8 = 1.0f;
    m_CatchUpTime = 0.0f;
    m_Value4c8 = 0;
    m_IsFinished = 0;
    m_IsFinishPending = 0;
    m_IsFading = 0;
    m_IsFadePending = 0;
    m_Reserved0b3 = 0;
    m_OwnerGated = 0;
    m_Value0b6 = 1;
    m_Value0b7 = 0;
    m_Value0b8 = 0;
    m_AxisLengths = UnitScale;
    m_Vector2c0 = UnitScale;
    m_Vector2d0 = {0.0f, 1.0f, 0.0f, 0.0f};
    m_Vector2e0 = {};
    m_ParticleScale = UnitScale;
    std::fill(std::begin(m_Scale), std::end(m_Scale), 1.0f);
    m_ScaleW = 0.0f;
    m_Vector310 = {};
    m_Color = Ones;
    m_Vector330 = {};
    m_RendererMaskA0 = 0;
    m_RendererMaskA8 = 0;
    m_Value350 = 0;
    m_CalcGroupMask = ~0ull;
    m_Value360 = 0;
    m_Value368 = 0;
    m_GroupMask = ~0ull;
    m_MethodMask = 0;
    m_ShownMask = ~u64{0};
    m_MatrixAxisX = AxisX;
    m_MatrixAxisY = AxisY;
    m_MatrixAxisZ = AxisZ;
    std::fill(std::begin(m_SortAxis), std::end(m_SortAxis), 0.0f);
    const nn::util::Float4 columns[] = {AxisX, AxisY, AxisZ, {}};
    for (s32 i = 0; i < 4; ++i) {
        m_World[i][0] = columns[i].x;
        m_World[i][1] = columns[i].y;
        m_World[i][2] = columns[i].z;
        m_World[i][3] = columns[i].w;
    }
    m_Value3b8 = 0;
    m_CalcedEmitterCount = 0;
    m_CpuParticleCount = 0;
    m_ComputeParticleCount = 0;
    m_GpuParticleCount = 0;
    m_EmitterCalcCount = 0;
}

bool EmitterSet::Create(const EmitterSetOwner& owner, s32 number, const EmitterSetCreateInfo& info) {
    m_pContext = info.pContext;
    m_pCalcedSetBits = info.pCalcedSetBits;
    LinearAllocator allocator;
    if (!CreateMemory(owner, info, allocator)) return false;
    if (!CreateGpuMemory(owner, info)) return false;
    if (!CreateEmitters(owner)) return false;

    ResetValues();
    m_pOwner = &owner;
    m_pValueOwner = &owner;
    m_Number = number;
    m_Duration = info.pSystem->GetDuration();
    m_RandomSeed = info.pContext->random.Random::GetU32Below(~0u);
    ounce::StableVfxSetSeed(this, owner.pName, &m_RandomSeed);   // DEVIATION(rand-vfx-seeds)
    m_UserData = info.userData;
    m_GroupIndex = info.groupIndex;
    m_OccluderCull = owner.isOccluderCulled & 1;
    m_Alive = 1;
    m_IsInitPending = 1;
    m_pSetupMemory = allocator.GetMemory() + allocator.GetUsedSize();
    m_SetupMemorySize = allocator.GetSize() - allocator.GetUsedSize();
    m_EmitterUserData = info.emitterUserData;
    return true;
}

namespace {

// A vector in the emitter's memory, forgotten when it is set up
template <class T>
void ForgetVector(T*& pData, s32& count, s32& capacity, u8& isSetUp) {
    if (isSetUp != 1) return;
    isSetUp = 0;
    pData = nullptr;
    count = 0;
    capacity = 0;
}

void ForgetList(ModuleList& list) {
    if (list.isCountKept != 1) return;
    list.isCountKept = 0;
    list.pIndices = nullptr;
    list.count = 0;
    list.capacity = 0;
}

}  // namespace

// The modules and renderers are finalized, then freed (or only destroyed when they are in the emitter's memory); the
// vectors in the emitter's memory are forgotten, its GPU memory given back
void Emitter::Destroy(const EmitterDestroyInfo& info) {
    NotifyDestroyedParticles(info);
    m_IsInitialized = 0;
    Heap& heap = *info.pContext->GetHostSetHeap();
    GpuHeap* pGpuHeap = info.pContext->pGpuHeap;

    ModuleDestroyInfo destroy;
    destroy.pContext = info.pContext;
    destroy.pSystem = info.pSystem;
    destroy.pEmitterSet = info.pEmitterSet;
    destroy.pEmitter = this;
    destroy.userData = info.userData;
    if (m_IsRendererCountKept == 1) {
        for (s32 i = 0; i < m_RendererCount; ++i) {
            Renderer* pRenderer = m_ppRenderers[i];
            if (pRenderer == nullptr) continue;
            if (info.pSystem->HasRendererDestroyCallbacks()) info.pSystem->InvokeRendererDestroy(pRenderer, destroy);
            const bool isAllocatorGiven = pRenderer->IsAllocatorGiven();
            pRenderer->Finalize(destroy);
            if (!isAllocatorGiven) {
                heap.Free(pRenderer);
            } else {
                pRenderer->DestroyInPlace();
            }
        }
        m_IsRendererCountKept = 0;
        m_ppRenderers = nullptr;
        m_RendererCount = 0;
        m_RendererCapacity = 0;
        for (ModuleList* pList : {&m_Unk3Renderers, &m_CalcRenderers, &m_PostCalcRenderers, &m_Unk7Renderers,
                                  &m_ParticleCalcRenderers, &m_GpuWriteRenderers, &m_ComputeRenderers, &m_CopyRenderers,
                                  &m_GpuWriteSecondRenderers}) {
            ForgetList(*pList);
        }
    }
    ForgetVector(m_pListEntries, m_ListEntryCount, m_ListEntryCapacity, m_IsListEntryCountKept);
    if (m_IsModuleCountKept == 1) {
        for (s32 i = 0; i < m_ModuleCount; ++i) {
            Module* pModule = m_ppModules[i];
            if (pModule == nullptr) continue;
            if (info.pSystem->HasModuleDestroyCallbacks()) info.pSystem->InvokeModuleDestroy(pModule, destroy);
            const bool isAllocatorGiven = pModule->IsAllocatorGiven();
            pModule->Finalize(destroy);
            if (!isAllocatorGiven) {
                heap.Free(pModule);
            } else {
                pModule->DestroyInPlace();
            }
        }
        m_IsModuleCountKept = 0;
        m_ppModules = nullptr;
        m_ModuleCount = 0;
        m_ModuleCapacity = 0;
        for (ModuleList* pList : {&m_Unk3Modules, &m_CalcModules, &m_PostCalcModules, &m_Unk7Modules,
                                  &m_ParticlePreCalcModules, &m_ParticleCalcModules, &m_GpuWriteModules,
                                  &m_ComputeModules, &m_StateModules}) {
            ForgetList(*pList);
        }
    }
    if (m_ParticleBuffer.IsValid()) m_ParticleBuffer.Reset();
    if (m_EmitterBlock4f0.IsValid()) m_EmitterBlock4f0.Reset();
    if (m_AttributeBuffer.IsValid()) m_AttributeBuffer.Reset();
    if (m_ParticleMemorySize != 0) {
        m_pParticleMemory = nullptr;
        m_ParticleMemorySize = 0;
    }
    ForgetVector(m_pLiveList, m_LiveListCapacity, m_LiveListMemoryCount, m_IsLiveListCountKept);
    ForgetVector(m_pParticleUserData, m_ParticleUserDataCount, m_ParticleUserDataCapacity, m_IsParticleUserDataCountKept);
    ForgetVector(m_pLifeSlots, m_LifeSlotCount, m_LifeSlotCapacity, m_IsLifeSlotCountKept);
    ForgetVector(m_pCpuSlots, m_CpuSlotCount, m_CpuSlotCapacity, m_IsCpuSlotCountKept);
    if (m_HeapMemorySize != 0) {
        if (m_IsHeapMemoryOwned == 1) heap.Free(m_pHeapMemory);
        m_pHeapMemory = nullptr;
        m_HeapMemorySize = 0;
    }
    if (m_EmitterAttributes.IsValid()) m_EmitterAttributes.Reset();
    if (m_EmitterValueMemorySize != 0) {
        m_pEmitterValueMemory = nullptr;
        m_EmitterValueMemorySize = 0;
    }
    if (m_Buffer288.IsValid()) m_Buffer288.Reset();
    if (m_EmitterBuffer.IsValid()) m_EmitterBuffer.Reset();
    if (m_pOwnerState != nullptr && info.pSystem->HasEmitterDestroyCallbacks()) info.pSystem->InvokeEmitterDestroy(this, info);
    if (m_OwnGpuBuffer.IsValid()) {
        pGpuHeap->Free(m_OwnGpuBuffer.GetPoolOffset());
        m_OwnGpuBuffer.Finalize();
    }
    m_ComputeParticleCount = 0;
    m_pOwner = nullptr;
    m_pInitOwner = nullptr;
    m_pOwnerState = nullptr;
}

// The emitters are destroyed in place (their memory is the set's), the set's memory and GPU memory given back; its
// reference to its resource goes two swaps later
void EmitterSet::Destroy(const EmitterSetDestroyInfo& info) {
    if (m_pContext == nullptr) return;
    m_IsInitPending = 0;
    m_pSetupMemory = nullptr;
    m_SetupMemorySize = 0;
    m_EmitterUserData = 0;
    GpuHeap* pGpuHeap = info.pContext->pGpuHeap;
    Heap* pSetHeap = info.pContext->GetHostSetHeap();

    EmitterDestroyInfo emitterInfo;
    emitterInfo.pContext = info.pContext;
    emitterInfo.pSystem = info.pSystem;
    emitterInfo.pEmitterSet = this;
    emitterInfo.userData = info.userData;
    if (m_IsEmitterListReady == 1) {
        for (s32 i = 0; i < m_AllEmitterCount; ++i) {
            Emitter* pEmitter = m_ppAllEmitters[i];
            if (pEmitter == nullptr) continue;
            pEmitter->Destroy(emitterInfo);
            pEmitter->Emitter::~Emitter();   // f_8125b2a0
        }
        m_IsEmitterListReady = 0;
        m_ppAllEmitters = nullptr;
        m_AllEmitterCount = 0;
        m_AllEmitterCapacity = 0;
    }
    if (m_IsEmittersReady == 1) {
        m_IsEmittersReady = 0;
        m_ppEmitters = nullptr;
        m_EmittersSize = 0;
        m_EmittersCapacity = 0;
    }
    if (m_IsDrawOrderReady == 1) {
        m_IsDrawOrderReady = 0;
        m_ppDrawOrder = nullptr;
        m_DrawOrderSize = 0;
        m_DrawOrderCapacity = 0;
    }
    if (m_Buffer.IsValid()) m_Buffer.Finalize();
    if (m_BufferPoolOffset >= 0) {
        pGpuHeap->Free(m_BufferPoolOffset);
        m_BufferPoolOffset = -1;
    }
    // The set's values go, so the next Init starts with no channels
    if (m_Attributes.IsValid()) m_Attributes.Reset();
    if (m_ValueMemorySize != 0) {
        m_pValueMemory = nullptr;
        m_ValueMemorySize = 0;
    }
    if (info.pSystem->HasEmitterSetDestroyCallbacks()) info.pSystem->InvokeEmitterSetDestroy(this, info);
    if (m_pOwner != nullptr && m_pOwner->pResource != nullptr) info.pSystem->ReleaseResourceLater(m_pOwner->pResource);
    if (m_IsEmitterSlotsReady == 1) {
        for (s32 i = 0; i < m_EmitterSlotCount; ++i) {
            EmitterSlot& slot = m_pEmitterSlots[i];
            if (slot.memorySize != 0) {
                slot.pMemory = nullptr;
                slot.memorySize = 0;
            }
            if (slot.hasGpuMemory) {
                slot.gpuOffset = 0;
                slot.gpuSize = 0;
                slot.hasGpuMemory = 0;
            }
        }
        m_IsEmitterSlotsReady = 0;
        m_pEmitterSlots = nullptr;
        m_EmitterSlotCount = 0;
        m_EmitterSlotCapacity = 0;
    }
    if (m_EmitterGpuBuffer.IsValid()) {
        pGpuHeap->Free(m_EmitterGpuPoolOffset);
        m_EmitterGpuBuffer.Finalize();
        m_EmitterGpuPoolOffset = -1;
    }
    if (m_MemorySize != 0) {
        pSetHeap->Free(m_pMemory);
        m_pMemory = nullptr;
        m_MemorySize = 0;
    }
    m_RandomSeed = 0;
    m_IsFinished = 0;
    m_IsFinishPending = 0;
    m_IsFading = 0;
    m_IsFadePending = 0;
    m_Alive = 0;
    m_pCalcedSetBits = nullptr;
    m_pContext = nullptr;
    m_pOwner = nullptr;
    m_InitPendingEmitterCount = 0;
    m_Index = -1;
}

}  // namespace nn::vfx
