// An emitter's setup (Emitter::Init, vfx_emitter_init): its modules and renderers, its memory, its first values.
#include "nn/vfx/vfx_EmitterInit.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "nn/util/util_Memory.h"
#include "vfx_EngineVirtuals.h"

namespace nn::vfx {
namespace {

template <typename T>
T* AllocateArray(LinearAllocator& allocator, s64 count, u64 alignment) {
    return static_cast<T*>(allocator.Allocate(static_cast<u64>(count) * sizeof(T), alignment));
}

// A list of at most capacity modules or renderers
bool InitList(ModuleList& list, LinearAllocator& allocator, s32 capacity) {
    u8* pIndices = nullptr;
    if (capacity != 0) {
        pIndices = AllocateArray<u8>(allocator, capacity, 1);
        if (pIndices == nullptr) return false;
    }
    list.pIndices = pIndices;
    list.count = capacity;
    list.capacity = capacity;
    list.isCountKept = 1;
    list.unk11 = 0;
    return true;
}

// The modules or renderers with an event, in their order
template <typename T>
void ListWithEvent(ModuleList& list, T* const* ppItems, s32 itemCount, ModuleEvent event) {
    s32 count = 0;
    for (s32 i = 0; i < itemCount; ++i) {
        if (ppItems[i]->HasEvent(event)) list.pIndices[count++] = static_cast<u8>(i);
    }
    if ((list.isCountKept & 1) != 0) list.count = count;
}

// The array of modules or renderers: all null
template <typename T>
bool InitPointerArray(T* const** pppOut, LinearAllocator& allocator, s32 count) {
    *pppOut = nullptr;
    if (count == 0) return true;
    T** ppItems = AllocateArray<T*>(allocator, count, alignof(T*));
    if (ppItems == nullptr) return false;
    std::fill_n(ppItems, std::max(count, 0), nullptr);
    *pppOut = ppItems;
    return true;
}

template <typename T>
bool HasNull(T* const* ppItems, s32 count) {
    return std::find(ppItems, ppItems + count, nullptr) != ppItems + count;
}

void SetSlotAttribute(ParticleAttributeRef* pOut, ParticleAttributeBuffer& attributes, ParticleAttributeSource source) {
    pOut->pBuffer = &attributes;
    pOut->offset = 0;
    pOut->unk10 = 0;
    pOut->source = source;
}

void AddBuffer(MemorySizeCounter& counter, const nn::gfx::Device* pDevice, s64 size, s32 copyCount) {
    const s64 total = CalcGpuBufferSize(pDevice, size, copyCount, EmitterBufferUsage);
    if (total != 0) counter.Add(static_cast<u64>(total), GetGpuBufferAlignment(pDevice, EmitterBufferUsage));
}

// Where a buffer's copies go. False: no room. No buffer at all: *ppOut is null.
bool AllocateBuffer(u8** ppOut, EmitterGpuMemory& gpu, const nn::gfx::Device* pDevice, s64 size, s32 copyCount) {
    const s64 total = CalcGpuBufferSize(pDevice, size, copyCount, EmitterBufferUsage);
    const u64 alignment = GetGpuBufferAlignment(pDevice, EmitterBufferUsage);
    *ppOut = nullptr;
    if (total == 0) return true;
    *ppOut = static_cast<u8*>(gpu.allocator.Allocate(static_cast<u64>(total), alignment));
    return *ppOut != nullptr;
}

}  // namespace

u64 GetGpuBufferAlignment(const nn::gfx::Device* pDevice, u32 usage) {
    return nn::gfx::GetBufferAlignment(pDevice, usage);
}

s64 CalcGpuBufferSize(const nn::gfx::Device* pDevice, s64 size, s32 copyCount, u32 usage) {
    const s64 alignment = static_cast<s64>(GetGpuBufferAlignment(pDevice, usage));
    return ((size + alignment - 1) & -alignment) * copyCount;
}

void EmitterBuffer::Init(const nn::gfx::Device* pDevice, u8* pMapped, const nn::gfx::GpuAddress& address, s64 size,
                         s32 copyCount, u32 usage) {
    m_BaseAddress = address;
    m_CopyCount = static_cast<u8>(copyCount);
    m_Stride = static_cast<u64>(CalcGpuBufferSize(pDevice, size, 1, usage));
    m_Size = static_cast<u64>(size);
    m_TotalSize = m_Stride * static_cast<u64>(static_cast<s64>(copyCount));
    m_pMapped = pMapped;
    m_MappedSize = m_TotalSize;
    m_IsValid = 1;
}

void EmitterBlock::Init(const nn::gfx::Device* pDevice, u8* pMapped, const nn::gfx::GpuAddress& address, s32 copyCount,
                        u32 usage) {
    m_BaseAddress = address;
    m_CopyCount = static_cast<u8>(copyCount);
    m_Stride = static_cast<u64>(CalcGpuBufferSize(pDevice, BlockSize, 1, usage));
    m_TotalSize = m_Stride * static_cast<u64>(static_cast<s64>(copyCount));
    m_pMemory = pMapped;
    m_MemorySize = m_TotalSize;
    m_pMapped = pMapped;
    m_IsValid = 1;
}

FindResult ParticleAttributeBuffer::FindFloat(const f32** ppOut, u64 id) const {
    constexpr s32 kKind_Shared = 1;   // (0: each particle has its own)
    if (isChannelTableReady != 1) return FindResult::NotFound;
    const AttributeChannel* pBegin = pChannels;
    const AttributeChannel* pEnd = pBegin + channelCount;
    const AttributeChannel* pChannel =
        std::lower_bound(pBegin, pEnd, id, [](const AttributeChannel& a, u64 b) { return a.id > b; });
    if (pChannel == pEnd || pChannel->id != id) return FindResult::NotFound;
    const AttributeChannelDesc& desc = *pChannel->pDesc;
    if (desc.GetKind() < kKind_Shared) return FindResult::WrongKind;
    if (desc.GetType() != AttributeType_Float) return FindResult::WrongType;
    if (pChannel->value.pValue == nullptr) return FindResult::NotFound;
    *ppOut = static_cast<const f32*>(pChannel->value.pValue);
    return FindResult::Found;
}

FindResult Emitter::FindRendererFloat(const f32** ppOut, const RendererData& renderer, std::string_view name) const {
    std::string channel(renderer.pTypeName);
    channel.append("/").append(name);
    const u64 id = m_pOwner->CalcChannelId(channel);
    for (const ParticleAttributeBuffer* pValues : {&m_AttributeBuffer, &m_EmitterAttributes, &m_pOwner->attributes}) {
        const FindResult result = pValues->FindFloat(ppOut, id);
        if (result != FindResult::NotFound) return result;
    }
    return FindResult::NotFound;   // (the set's owner, which the game asks last, has no values of a renderer)
}

void ParticleAttributeBuffer::FindChannel(ParticleAttributeRef* pOut, u64 id, AttributeType type, s32 kind) {
    if (isChannelTableReady != 1) return;
    AttributeChannel* pEnd = pChannels + channelCount;
    AttributeChannel* pChannel =
        std::lower_bound(pChannels, pEnd, id, [](const AttributeChannel& a, u64 b) { return a.id > b; });
    if (pChannel == pEnd || pChannel->id != id) return;
    const AttributeChannelDesc& desc = *pChannel->pDesc;
    if (desc.GetKind() < kind || desc.GetType() != type) return;
    pOut->pBuffer = this;
    pOut->offset = desc.GetOffset();
    pOut->unk10 = desc.GetUnk27();
    pOut->source = ParticleAttributeSource(0);
}

u64 Module::CollectEvents() {
    u64 mask = 0;
    const auto add = [&](ModuleEvent event, bool isUsed) { mask |= u64(isUsed) << event; };
    add(ModuleEvent_Init, HasInitEvent());
    add(ModuleEvent_Start, HasStartEvent());
    add(ModuleEvent_AttributeBind, HasAttributeBindEvent());
    add(ModuleEvent_Unk3, HasUnk3Event());
    add(ModuleEvent_CalcBegin, HasCalcBeginEvent());
    add(ModuleEvent_Calc, HasCalcEvent());
    add(ModuleEvent_PostCalc, HasPostCalcEvent());
    add(ModuleEvent_Unk7, HasUnk7Event());
    add(ModuleEvent_Finish, HasFinishEvent());
    add(ModuleEvent_ParticleInit, HasParticleInitEvent());
    add(ModuleEvent_ParticlePreCalc, HasParticlePreCalcEvent());
    add(ModuleEvent_ParticleCalc, HasParticleCalcEvent());
    add(ModuleEvent_ParticleKill, HasParticleKillEvent());
    add(ModuleEvent_GpuWrite, HasGpuWriteEvent());
    add(ModuleEvent_Compute, HasComputeEvent());
    add(ModuleEvent_State, HasStateEvent());
    add(ModuleEvent_Unk16, HasUnk16Event());
    add(ModuleEvent_EmitCount, HasEmitCountEvent());
    add(ModuleEvent_EmitBatch, HasEmitBatchEvent());
    add(ModuleEvent_EmitShape, HasEmitShapeEvent());
    add(ModuleEvent_Restart, HasRestartEvent());
    SetEventMask(mask);
    return mask;
}

u64 Renderer::CollectEvents() {
    u64 mask = 0;
    const auto add = [&](ModuleEvent event, bool isUsed) { mask |= u64(isUsed) << event; };
    add(ModuleEvent_Init, HasInitEvent());
    add(ModuleEvent_Start, HasStartEvent());
    add(ModuleEvent_AttributeBind, HasAttributeBindEvent());
    add(ModuleEvent_Unk3, HasUnk3Event());
    add(ModuleEvent_CalcBegin, HasCalcBeginEvent());
    add(ModuleEvent_Calc, HasCalcEvent());
    add(ModuleEvent_PostCalc, HasPostCalcEvent());
    add(ModuleEvent_Unk7, HasUnk7Event());
    add(ModuleEvent_Finish, HasFinishEvent());
    add(ModuleEvent_ParticleInit, HasParticleInitEvent());
    add(ModuleEvent_ParticleCalc, HasParticleCalcEvent());
    add(ModuleEvent_ParticleKill, HasParticleKillEvent());
    add(ModuleEvent_GpuWrite, HasGpuWriteEvent());
    add(ModuleEvent_Compute, HasComputeEvent());
    add(ModuleEvent_Copy, HasCopyEvent());
    add(ModuleEvent_GpuWriteSecond, HasGpuWriteSecondEvent());
    add(ModuleEvent_Restart, HasRestartEvent());
    SetEventMask(mask);
    return mask;
}

bool Emitter::InitListEntries(LinearAllocator& allocator) {
    const s32 count = m_pInitOwner->listEntryCount;
    EmitterListEntry* pEntries = nullptr;
    if (count != 0) {
        pEntries = AllocateArray<EmitterListEntry>(allocator, count, 8);
        if (pEntries == nullptr) return false;
    }
    m_pListEntries = pEntries;
    m_ListEntryCount = count;
    m_ListEntryCapacity = count;
    m_IsListEntryCountKept = 1;
    m_Unk961 = 0;
    return true;
}

bool Emitter::InitEmitterAttributes(const EmitterInitInfo& info, LinearAllocator& allocator, std::string_view name) {
    if (m_EmitterAttributes.IsEmpty()) return true;
    const s32 size = m_pOwnerState->emitterRecordSize;
    u8* pMemory = nullptr;
    if (size >= 1) {
        pMemory = static_cast<u8*>(allocator.Allocate(static_cast<u64>(size), 0x10));
        if (pMemory == nullptr) return false;
    }
    m_pEmitterValueMemory = pMemory;
    m_EmitterValueMemorySize = size;

    AttributeBufferInitInfo init;
    init.pOwner = this;
    init.pCurveFunctions = info.event.pCurveFunctions;
    init.unk10 = info.event.pContext->unk28;
    init.unk18 = info.event.unk10;
    return m_EmitterAttributes.InitRecords(allocator, m_pEmitterValueMemory, static_cast<u64>(m_EmitterValueMemorySize),
                                           m_pOwnerState->emitterLayout, m_pOwnerState->emitterRecordSize, init, 1,
                                           name);
}

bool Emitter::CreateModules(const EmitterInitInfo& info, LinearAllocator& allocator) {
    const s32 count = m_pInitOwner->moduleResourceCount;
    Module* const* ppModules = nullptr;
    if (!InitPointerArray(&ppModules, allocator, count)) return false;
    m_ppModules = ppModules;
    m_ModuleCount = count;
    m_ModuleCapacity = count;
    m_IsModuleCountKept = 1;
    m_Unk049 = 0;
    for (ModuleList* pList : {&m_Unk3Modules, &m_CalcModules, &m_PostCalcModules, &m_Unk7Modules,
                              &m_ParticlePreCalcModules, &m_ParticleCalcModules, &m_GpuWriteModules, &m_ComputeModules,
                              &m_StateModules}) {
        if (!InitList(*pList, allocator, count)) return false;
    }

    ModuleCreateInfo create;
    create.pContext = info.event.pContext;
    create.unk08 = info.event.unk10;
    create.pSystem = info.event.pSystem;
    create.pEmitterSet = info.event.pEmitterSet;
    create.pEmitter = this;
    create.unk28 = info.event.unk28;
    create.pAllocator = &allocator;
    for (s32 i = 0; i < count; ++i) {
        ModuleResource* pResource = m_pInitOwner->ppModuleResources[i];
        if (pResource == nullptr) return false;
        Module* pModule = virtuals::Create(*pResource, create);
        if (pModule == nullptr) return false;
        const_cast<Module**>(m_ppModules)[i] = pModule;
        if (!info.event.pSystem->InvokeModuleCreate(pModule, pResource, create)) return false;
    }
    return !HasNull(m_ppModules, m_ModuleCount);
}

bool Emitter::CreateRenderers(const EmitterInitInfo& info, LinearAllocator& allocator) {
    RendererCreateInfo create;
    create.pContext = info.event.pContext;
    create.unk08 = info.event.unk10;
    create.pSystem = info.event.pSystem;
    create.pGpuInfo = &info.event.pSystem->GpuInfoRef();
    create.pEmitterSet = info.event.pEmitterSet;
    create.pEmitter = this;
    create.unk30 = info.event.unk28;
    create.pAllocator = &allocator;

    const s32 count = m_pInitOwner->rendererResourceCount;
    Renderer* const* ppRenderers = nullptr;
    if (!InitPointerArray(&ppRenderers, allocator, count)) return false;
    m_ppRenderers = ppRenderers;
    m_RendererCount = count;
    m_RendererCapacity = count;
    m_IsRendererCountKept = 1;
    m_Unk061 = 0;
    for (ModuleList* pList : {&m_Unk3Renderers, &m_CalcRenderers, &m_PostCalcRenderers, &m_Unk7Renderers,
                              &m_ParticleCalcRenderers, &m_GpuWriteRenderers, &m_ComputeRenderers, &m_CopyRenderers,
                              &m_GpuWriteSecondRenderers}) {
        if (!InitList(*pList, allocator, count)) return false;
    }

    for (s32 i = 0; i < count; ++i) {
        RendererModuleResource* pResource = m_pInitOwner->ppRendererResources[i];
        if (pResource == nullptr) return false;
        Renderer* pRenderer = virtuals::Create(*pResource, create);
        if (pRenderer == nullptr) return false;
        const_cast<Renderer**>(m_ppRenderers)[i] = pRenderer;
        if (!info.event.pSystem->InvokeRendererCreate(pRenderer, pResource, create)) return false;
    }
    return !HasNull(m_ppRenderers, m_RendererCount);
}

void Emitter::FindTransform() {
    const EmitterOwner& owner = *m_pOwner;
    const auto findFloat3 = [this](const nn::util::Float3** ppOut, const nn::util::Float3* pKnown, std::string_view name) {
        if (pKnown != nullptr) *ppOut = pKnown;
        else virtuals::FindFloat3(*this, ppOut, name);
    };
    if (owner.pFollowType != nullptr) m_pFollowType = owner.pFollowType;
    else virtuals::FindInt(*this, &m_pFollowType, "ParticleFollowType/ParticleFollowType");
    findFloat3(&m_pScale, owner.pTransformScale, "EmitterTransform/EmitterTransformScale");
    findFloat3(&m_pRotate, owner.pTransformRotation, "EmitterTransform/EmitterTransformRotation");
    findFloat3(&m_pRotateRandomRange, owner.pTransformRandomRotation, "EmitterTransform/EmitterTransformRandomRotation");
    findFloat3(&m_pTranslate, owner.pTransformPosition, "EmitterTransform/EmitterTransformPosition");
    findFloat3(&m_pTranslateRandomRange, owner.pTransformRandomPosition,
               "EmitterTransform/EmitterTransformRandomPosition");
    if (owner.pIsRandomWidthUpdateEnabled != nullptr) m_pIsRandomWidthUpdateEnabled = owner.pIsRandomWidthUpdateEnabled;
    else virtuals::FindBool(*this, &m_pIsRandomWidthUpdateEnabled, "EmitterTransform/IsRandomWidthUpdateEnabled");
}

// Sorts the modules and the renderers, and asks them for their events
void Emitter::CollectEvents() {
    Module** ppModules = const_cast<Module**>(m_ppModules);
    Renderer** ppRenderers = const_cast<Renderer**>(m_ppRenderers);
    std::stable_sort(ppModules, ppModules + m_ModuleCount,
                     [](const Module* pA, const Module* pB) {
                         return virtuals::GetPriority(*pA) < virtuals::GetPriority(*pB);
                     });
    std::stable_sort(ppRenderers, ppRenderers + m_RendererCount,
                     [](const Renderer* pA, const Renderer* pB) {
                         return virtuals::GetPriority(*pA) < virtuals::GetPriority(*pB);
                     });
    m_ModuleEventMask = 0;
    m_RendererEventMask = 0;
    for (s32 i = 0; i < m_ModuleCount; ++i) m_ModuleEventMask |= virtuals::CollectEvents(*m_ppModules[i]);
    for (s32 i = 0; i < m_RendererCount; ++i) m_RendererEventMask |= virtuals::CollectEvents(*m_ppRenderers[i]);
}

void Emitter::ListModulesByEvent() {
    const auto list = [this](ModuleList& modules, ModuleEvent event) {
        ListWithEvent(modules, m_ppModules, m_ModuleCount, event);
    };
    list(m_Unk3Modules, ModuleEvent_Unk3);
    list(m_CalcModules, ModuleEvent_Calc);
    list(m_PostCalcModules, ModuleEvent_PostCalc);
    list(m_Unk7Modules, ModuleEvent_Unk7);
    list(m_ParticlePreCalcModules, ModuleEvent_ParticlePreCalc);
    list(m_ParticleCalcModules, ModuleEvent_ParticleCalc);
    list(m_GpuWriteModules, ModuleEvent_GpuWrite);
    list(m_ComputeModules, ModuleEvent_Compute);
    list(m_StateModules, ModuleEvent_State);
}

void Emitter::ListRenderersByEvent() {
    const auto list = [this](ModuleList& renderers, ModuleEvent event) {
        ListWithEvent(renderers, m_ppRenderers, m_RendererCount, event);
    };
    list(m_Unk3Renderers, ModuleEvent_Unk3);
    list(m_CalcRenderers, ModuleEvent_Calc);
    list(m_PostCalcRenderers, ModuleEvent_PostCalc);
    list(m_Unk7Renderers, ModuleEvent_Unk7);
    list(m_ParticleCalcRenderers, ModuleEvent_ParticleCalc);
    list(m_GpuWriteRenderers, ModuleEvent_GpuWrite);
    list(m_ComputeRenderers, ModuleEvent_Compute);
    list(m_CopyRenderers, ModuleEvent_Copy);
    list(m_GpuWriteSecondRenderers, ModuleEvent_GpuWriteSecond);
}

bool Emitter::InitModules(const EmitterInitInfo& info) {
    System& system = *info.event.pSystem;
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        Module* pModule = m_ppModules[i];
        if (!pModule->HasEvent(ModuleEvent_Init)) continue;
        ModuleInitInfo init;
        init.pContext = info.event.pContext;
        init.pSystem = info.event.pSystem;
        init.pEmitterSet = info.event.pEmitterSet;
        init.pEmitter = this;
        init.unk20 = info.event.unk28;
        init.pIsFadingIn = &m_IsFadingIn;
        init.pIsEmissionStopped = &m_IsEmissionStopped;
        if (!virtuals::Init(*pModule, init)) return false;
        if (!system.InvokeModuleInit(pModule, virtuals::GetResource(*pModule), init)) return false;
    }
    for (s32 i = 0; i < m_RendererCount; ++i) {
        Renderer* pRenderer = m_ppRenderers[i];
        if (!pRenderer->HasEvent(ModuleEvent_Init)) continue;
        RendererInitInfo init;
        init.pContext = info.event.pContext;
        init.pSystem = info.event.pSystem;
        init.pEmitterSet = info.event.pEmitterSet;
        init.pEmitter = this;
        init.unk28 = info.event.unk28;
        if (!virtuals::Init(*pRenderer, init)) return false;
        if (!system.InvokeRendererInit(pRenderer, virtuals::GetResource(*pRenderer), init)) return false;
    }
    EmitterEventInfo event = info.event;
    return system.InvokeEmitterModulesInit(this, *m_pInitOwner, event);
}

// When the emission ends: the later of the two kinds' starts plus the longer of their durations
void Emitter::InitEndTime() {
    const EmitterOwner& owner = *m_pOwner;
    m_FadeScale = 1.0f;
    m_FadeValue = m_IsFadingIn != 0 ? 0.0f : 1.0f;
    if (owner.pIsInfiniteLifespan != nullptr) m_pIsInfiniteLifespan = owner.pIsInfiniteLifespan;
    else virtuals::FindBool(*this, &m_pIsInfiniteLifespan, "ParticleLifetime/IsInfiniteLifespanEnabled");

    const s32* pTimeStart = owner.pTimeBasedStartFrame;
    if (pTimeStart == nullptr) virtuals::FindInt(*this, &pTimeStart, "EmissionTimeBased/StartFrame");
    const s32* pTimeDuration = owner.pTimeBasedDuration;
    if (pTimeDuration == nullptr) virtuals::FindInt(*this, &pTimeDuration, "EmissionTimeBased/EmissionDuration");
    const s32* pDistanceStart = owner.pDistanceBasedStartFrame;
    if (pDistanceStart == nullptr) virtuals::FindInt(*this, &pDistanceStart, "EmissionDistanceBased/StartFrame");
    const s32* pDistanceDuration = owner.pDistanceBasedDuration;
    if (pDistanceDuration == nullptr) virtuals::FindInt(*this, &pDistanceDuration, "EmissionDistanceBased/EmissionDuration");

    s32 start, duration;
    if (pTimeStart == nullptr || pTimeDuration == nullptr) {
        start = *pDistanceStart;
        duration = *pDistanceDuration;
    } else if (pDistanceStart == nullptr || pDistanceDuration == nullptr) {
        start = *pTimeStart;
        duration = *pTimeDuration;
    } else {
        start = std::max(*pTimeStart, *pDistanceStart);
        duration = std::max(*pTimeDuration, *pDistanceDuration);
    }
    m_EndTime = static_cast<f32>(start + duration);
}

void Emitter::InitTransformRandom() {
    const auto draw = [this] {
        nn::util::Float3 random;
        random.x = m_pRandom->Random::GetF32Signed();
        random.y = m_pRandom->Random::GetF32Signed();
        random.z = m_pRandom->Random::GetF32Signed();
        return random;
    };
    m_RotateRandom = draw();
    m_TranslateRandom = draw();
}

// A compute emitter's particles come in whole groups
void Emitter::InitParticleCapacity() {
    m_OwnerParticleCount = m_pInitOwner->particleCapacity;
    m_ComputeParticleCount = m_OwnerParticleCount;
    if (m_CalcType == EmitterCalcType_Compute) {
        const s32 group = std::abs(m_pInitOwner->computeGroupSize);
        m_ComputeParticleCount = (m_ComputeParticleCount + group - 1) & -group;
    }
}

bool Emitter::AllocateGpuMemory(const EmitterInitInfo& info, EmitterGpuMemory* pOut) {
    const InitContext& context = *info.event.pContext;
    const nn::gfx::Device* pDevice = context.pDevice;
    const s32 bufferCount = info.event.pSystem->GetBufferCount();
    MemorySizeCounter counter;
    const s64 particleSize = static_cast<s64>(m_pOwnerState->particleRecordSize) * m_ComputeParticleCount;
    AddBuffer(counter, pDevice, particleSize, IsCpuEmitter() ? bufferCount : 1);
    for (s32 i = 0; i < m_pInitOwner->rendererResourceCount; ++i) {
        const AlignedSize size = virtuals::GetGpuMemorySize(*m_pInitOwner->ppRendererResources[i]);
        if (size.size != 0) counter.Add(size.size, size.alignment);
    }
    AddBuffer(counter, pDevice, EmitterBlock::BlockSize, bufferCount);
    AddBuffer(counter, pDevice, static_cast<s64>(m_EmitterAttributes.size), bufferCount);
    AddBuffer(counter, pDevice, static_cast<s64>(m_ComputeParticleCount) * static_cast<s64>(sizeof(LiveListEntry)),
              bufferCount);

    const AlignedSize total = counter.Get();
    if (total.size == 0) return true;
    if (info.pGpuMemory != nullptr) {
        pOut->pMapped = info.pGpuMemory;
        pOut->address = info.gpuAddress;
        pOut->allocator.Init(info.pGpuMemory, info.gpuMemorySize);
        return true;
    }
    GpuHeap& heap = *context.pGpuHeap;
    const s64 offset = virtuals::Allocate(heap, total.size, total.alignment);
    if (offset < 0) return false;
    void* pPool = virtuals::GetMemoryPool(heap);
    const u32 poolType = virtuals::GetMemoryPoolType(heap);
    m_OwnGpuBuffer.Init(pDevice, pPool, poolType, offset, total.size, 1, EmitterBufferUsage,
                        "m_EmitterPreallocatedGpuBuffer");
    pOut->pMapped = static_cast<u8*>(m_OwnGpuBuffer.GetBuffer().Map());
    pOut->allocator.Init(pOut->pMapped, m_OwnGpuBuffer.GetTotalSize());
    pOut->address = m_OwnGpuBuffer.GetBaseAddress();
    return true;
}

// The particles' slots and records
bool Emitter::InitParticles(const EmitterInitInfo& info, LinearAllocator& allocator, EmitterGpuMemory& gpu,
                            std::string_view name) {
    const s32 count = m_ComputeParticleCount;
    if (count < 1) return true;
    const nn::gfx::Device* pDevice = info.event.pContext->pDevice;

    u64* pUserData = AllocateArray<u64>(allocator, count, 8);
    if (pUserData == nullptr) return false;
    m_pParticleUserData = pUserData;
    m_ParticleUserDataCount = count;
    m_ParticleUserDataCapacity = count;
    m_IsParticleUserDataCountKept = 1;
    m_Unk101 = 0;
    std::fill_n(pUserData, count, 0);

    ParticleLifeSlot* pLifeSlots = AllocateArray<ParticleLifeSlot>(allocator, count, 4);
    if (pLifeSlots == nullptr) return false;
    m_pLifeSlots = pLifeSlots;
    m_LifeSlotCount = count;
    m_LifeSlotCapacity = count;
    std::fill_n(pLifeSlots, count, ParticleLifeSlot{-1.0f, 0});
    m_IsLifeSlotCountKept = 1;
    m_Unk981 = 0;

    ParticleCpuSlot* pCpuSlots = AllocateArray<ParticleCpuSlot>(allocator, count, 4);
    if (pCpuSlots == nullptr) return false;
    m_pCpuSlots = pCpuSlots;
    m_CpuSlotCount = count;
    m_CpuSlotCapacity = count;
    std::fill_n(pCpuSlots, count, ParticleCpuSlot{});
    m_IsCpuSlotCountKept = 1;
    m_Unk999 = 0;

    const s64 stride = m_pOwnerState->particleRecordSize;
    const s64 size = stride * count;
    const s32 copyCount = IsCpuEmitter() ? info.event.pSystem->GetBufferCount() : 1;
    u8* pMapped = nullptr;
    if (!AllocateBuffer(&pMapped, gpu, pDevice, size, copyCount)) return false;
    if (pMapped != nullptr) {
        m_Buffer288.Init(pDevice, pMapped, gpu.GetAddress(pMapped), size, copyCount, EmitterBufferUsage);
    }

    if (m_AttributeBuffer.IsEmpty()) return true;
    u8* pRecords = nullptr;
    if (IsCpuEmitter()) {
        pRecords = static_cast<u8*>(allocator.Allocate(static_cast<u64>(size), 0x10));
        if (pRecords == nullptr) return false;
        m_pParticleMemory = pRecords;
        m_ParticleMemorySize = size;
    } else {
        pRecords = m_Buffer288.GetMapped(0);
    }
    AttributeBufferInitInfo init;
    init.pOwner = this;
    init.pCurveFunctions = info.event.pCurveFunctions;
    init.unk10 = info.event.pContext->unk28;
    init.unk18 = info.event.unk10;
    return m_AttributeBuffer.InitRecords(allocator, pRecords, static_cast<u64>(size), m_pOwnerState->particleLayout,
                                         stride, init, count, name);
}

bool Emitter::StartModules(const EmitterInitInfo& info, EmitterGpuMemory& gpu) {
    System& system = *info.event.pSystem;
    bool isEmissionReplaced = false;
    for (s32 i = 0; i < m_ModuleCount; ++i) isEmissionReplaced |= virtuals::IsEmissionReplaced(*m_ppModules[i]);
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        Module* pModule = m_ppModules[i];
        if (!pModule->HasEvent(ModuleEvent_Start)) continue;
        ModuleStartInfo start;
        start.pContext = info.event.pContext;
        start.pSystem = info.event.pSystem;
        start.pEmitterSet = info.event.pEmitterSet;
        start.pEmitter = this;
        start.pAttributes = &m_AttributeBuffer;
        start.unk28 = info.event.unk28;
        start.isEmissionReplaced = isEmissionReplaced;
        if (!virtuals::Start(*pModule, start)) return false;
        if (!system.InvokeModuleStart(pModule, virtuals::GetResource(*pModule), start)) return false;
    }
    for (s32 i = 0; i < m_RendererCount; ++i) {
        Renderer* pRenderer = m_ppRenderers[i];
        if (!pRenderer->HasEvent(ModuleEvent_Start)) continue;
        RendererStartInfo start;
        start.pContext = info.event.pContext;
        start.pSystem = info.event.pSystem;
        start.pEmitterSet = info.event.pEmitterSet;
        start.pEmitter = this;
        start.pAttributes = &m_AttributeBuffer;
        start.unk28 = info.event.unk28;
        start.pGpuAllocator = &gpu.allocator;
        start.pGpuMemory = gpu.pMapped;
        start.gpuAddress = gpu.address;
        start.gpuOffset = info.gpuOffset;
        if (!virtuals::Start(*pRenderer, start)) return false;

        RendererSecondStartInfo second;
        second.pContext = info.event.pContext;
        second.pSystem = info.event.pSystem;
        second.pEmitterSet = info.event.pEmitterSet;
        second.pEmitter = this;
        second.pAttributes = &m_AttributeBuffer;
        second.pRenderer = pRenderer;
        second.unk30 = info.event.unk28;
        if (!virtuals::StartSecond(*pRenderer, second)) return false;
        if (!system.InvokeRendererStart(pRenderer, virtuals::GetResource(*pRenderer), start)) return false;
    }
    EmitterEventInfo event = info.event;
    return system.InvokeEmitterStart(this, *m_pInitOwner, event);
}

// The list of the live particles, and the GPU buffers of the emitter's block, its values and the live list
bool Emitter::InitGpuBuffers(LinearAllocator& allocator, EmitterGpuMemory& gpu, const EmitterInitInfo& info) {
    const nn::gfx::Device* pDevice = info.event.pContext->pDevice;
    const s32 bufferCount = info.event.pSystem->GetBufferCount();
    LiveListEntry* pLiveList = AllocateArray<LiveListEntry>(allocator, m_ComputeParticleCount, 4);
    if (pLiveList == nullptr) return false;
    m_pLiveList = pLiveList;
    m_LiveListMemoryCount = m_ComputeParticleCount;
    m_LiveListCapacity = m_ComputeParticleCount;
    std::fill_n(pLiveList, m_ComputeParticleCount, LiveListEntry{});
    m_IsLiveListCountKept = 1;
    m_Unk2d9 = 0;

    u8* pMapped = nullptr;
    if (!AllocateBuffer(&pMapped, gpu, pDevice, EmitterBlock::BlockSize, bufferCount)) return false;
    if (pMapped != nullptr) {
        m_EmitterBlock4f0.Init(pDevice, pMapped, gpu.GetAddress(pMapped), bufferCount, EmitterBufferUsage);
    }
    const s64 valueSize = static_cast<s64>(m_EmitterAttributes.size);
    if (!AllocateBuffer(&pMapped, gpu, pDevice, valueSize, bufferCount)) return false;
    if (pMapped != nullptr) {
        m_EmitterBuffer.Init(pDevice, pMapped, gpu.GetAddress(pMapped), valueSize, bufferCount, EmitterBufferUsage);
    }
    if (m_AttributeBuffer.IsValid()) {
        const s64 listSize = static_cast<s64>(m_ComputeParticleCount) * static_cast<s64>(sizeof(LiveListEntry));
        if (!AllocateBuffer(&pMapped, gpu, pDevice, listSize, bufferCount)) return false;
        if (pMapped != nullptr) {
            m_ParticleBuffer.Init(pDevice, pMapped, gpu.GetAddress(pMapped), listSize, bufferCount, EmitterBufferUsage);
        }
    }
    return true;
}

// Where the particles' values are: in their slots, and in the record the shaders read. All particles start dead.
void Emitter::BindAttributes() {
    virtuals::FindWritableFloat(*this, &m_pTimeChannel, "BasicChannels/Time");
    if (!m_AttributeBuffer.IsValid()) return;
    const EmitterOwner& owner = *m_pOwner;
    ParticleAttributeBuffer& attributes = m_AttributeBuffer;
    attributes.FindChannel(&m_RecordLifespan, owner.lifespanId, AttributeType_Int, 1);
    SetSlotAttribute(&m_LifespanAttribute, attributes, ParticleAttributeSource_Lifespan);
    attributes.FindChannel(&m_RecordBirthTime, owner.birthTimeId, AttributeType_Float, 1);
    SetSlotAttribute(&m_SortValueAttribute, attributes, ParticleAttributeSource_LifeSlot);

    ParticleAccessor particle;
    particle.pAttributes = &attributes;
    particle.ppLifeSlots = &m_pLifeSlots;
    particle.ppCpuSlots = &m_pCpuSlots;
    for (s32 i = 0; i < m_ComputeParticleCount; ++i) {
        particle.index = i;
        particle.pLifeSlot = &m_pLifeSlots[i];
        particle.pCpuSlot = &m_pCpuSlots[i];
        particle.SetFloat(m_SortValueAttribute, -1.0f);
    }

    attributes.FindChannel(&m_RecordSlot00, owner.positionId, AttributeType_Float3, 1);
    SetSlotAttribute(&m_PositionAttribute, attributes, ParticleAttributeSource_CpuSlot00);
    attributes.FindChannel(&m_RecordSlot0c, owner.directionId, AttributeType_Float3, 1);
    SetSlotAttribute(&m_DirectionAttribute, attributes, ParticleAttributeSource_CpuSlot0c);
    attributes.FindChannel(&m_RecordSlot28, owner.deltaId, AttributeType_Float3, 1);
    SetSlotAttribute(&m_DeltaAttribute, attributes, ParticleAttributeSource_CpuSlot28);
    attributes.FindChannel(&m_RecordSlot18, owner.randomValueIds[0], AttributeType_Float, 1);
    SetSlotAttribute(&m_Slot18Attribute, attributes, ParticleAttributeSource_CpuSlot18);
    attributes.FindChannel(&m_RecordSlot1c, owner.randomValueIds[1], AttributeType_Float, 1);
    SetSlotAttribute(&m_Slot1cAttribute, attributes, ParticleAttributeSource_CpuSlot1c);
    attributes.FindChannel(&m_RecordSlot20, owner.randomValueIds[2], AttributeType_Float, 1);
    SetSlotAttribute(&m_Slot20Attribute, attributes, ParticleAttributeSource_CpuSlot20);
    attributes.FindChannel(&m_RecordSlot24, owner.randomValueIds[3], AttributeType_Float, 1);
    SetSlotAttribute(&m_Slot24Attribute, attributes, ParticleAttributeSource_CpuSlot24);
    attributes.FindChannel(&m_EmitterMatrixRow0Attribute, owner.emitterMatrixRowIds[0], AttributeType_Float4, 1);
    attributes.FindChannel(&m_EmitterMatrixRow1Attribute, owner.emitterMatrixRowIds[1], AttributeType_Float4, 1);
    attributes.FindChannel(&m_EmitterMatrixRow2Attribute, owner.emitterMatrixRowIds[2], AttributeType_Float4, 1);
    attributes.FindChannel(&m_RandomMomentumAttribute, owner.randomMomentumId, AttributeType_Float, 1);
}

void Emitter::BindModuleAttributes(const EmitterInitInfo& info) {
    System& system = *info.event.pSystem;
    const auto makeInfo = [&] {
        AttributeBindInfo bind;
        bind.pContext = info.event.pContext;
        bind.pSystem = info.event.pSystem;
        bind.pEmitterSet = info.event.pEmitterSet;
        bind.pEmitter = this;
        bind.pAttributes = &m_AttributeBuffer;
        bind.unk28 = info.event.unk28;
        return bind;
    };
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        Module* pModule = m_ppModules[i];
        if (!pModule->HasEvent(ModuleEvent_AttributeBind)) continue;
        AttributeBindInfo bind = makeInfo();
        virtuals::BindAttributes(*pModule, bind);
        system.InvokeModuleAttributeBind(pModule, virtuals::GetResource(*pModule), bind);
    }
    for (s32 i = 0; i < m_RendererCount; ++i) {
        Renderer* pRenderer = m_ppRenderers[i];
        if (!pRenderer->HasEvent(ModuleEvent_AttributeBind)) continue;
        AttributeBindInfo bind = makeInfo();
        virtuals::BindAttributes(*pRenderer, bind);
        system.InvokeRendererAttributeBind(pRenderer, virtuals::GetResource(*pRenderer), bind);
    }
    EmitterEventInfo event = info.event;
    system.InvokeEmitterAttributeBind(this, *m_pInitOwner, event);
}

void Emitter::ListEntries() {
    const s32 capacity = m_pInitOwner->listEntryCount;
    if (capacity == 0) return;
    s32 count = 0;
    for (s32 i = 0; i < m_ModuleCount && count < capacity; ++i) {
        count += virtuals::ListEntries(*m_ppModules[i], m_pListEntries + count);
    }
    for (s32 i = 0; i < m_RendererCount && count < capacity; ++i) {
        count += virtuals::ListEntries(*m_ppRenderers[i], m_pListEntries + count);
    }
    m_HasListEntries = count > 0;
}

void Emitter::CopyFirstEmitterValues(s32 bufferCount) {
    if (!m_EmitterBuffer.IsValid()) return;
    const ParticleAttributeBuffer& values = m_EmitterAttributes;
    for (s32 copy = 0; copy < bufferCount; ++copy) {
        u8* pMapped = m_EmitterBuffer.GetMapped(copy);
        if (values.recordCount < 2) {
            nn::util::CopyMemory(pMapped, values.pData, values.size);
        } else if (values.dirtyBegin <= values.dirtyEnd) {
            const u64 offset = values.stride * static_cast<u64>(static_cast<s64>(values.dirtyBegin));
            nn::util::CopyMemory(pMapped + offset, values.pData + offset,
                                 values.stride * static_cast<u64>(values.dirtyEnd - values.dirtyBegin + 1));
        }
    }
}

bool Emitter::Init(const EmitterOwner& owner, const EmitterInitInfo& info, std::string_view name) {
    System& system = *info.event.pSystem;
    LinearAllocator allocator;
    if (info.memorySize != 0) allocator.Init(info.pMemory, info.memorySize);

    m_MethodMask = 0;
    m_ComputeEmitCount = 0.0f;
    m_ComputeMask = 1;
    m_IsFirstCalc = 1;
    m_pInitOwner = &owner;
    m_ComputeCounterE0 = m_Time;
    m_Duration = system.GetDuration();
    m_ComputeParticleCount = 0;
    m_CalcType = static_cast<EmitterCalcType>(owner.pState->calcType);
    m_ParticleHead = -1;
    m_ParticleTail = -1;
    m_pOwnerState = owner.pState;

    if (!m_EmitterAttributes.InitChannels(allocator, m_pOwnerState->emitterLayout, name)) return false;
    if (!m_AttributeBuffer.InitChannels(allocator, m_pOwnerState->particleLayout, name)) return false;
    if (!InitListEntries(allocator)) return false;
    EmitterEventInfo event = info.event;
    if (!system.InvokeEmitterInit(this, owner, event)) return false;
    if (!InitEmitterAttributes(info, allocator, name)) return false;

    if (!CreateModules(info, allocator) || !CreateRenderers(info, allocator)) return false;
    FindTransform();
    CollectEvents();
    ListModulesByEvent();
    ListRenderersByEvent();
    if (!InitModules(info)) return false;

    InitEndTime();
    InitTransformRandom();
    InitParticleCapacity();
    EmitterGpuMemory gpu;
    if (!AllocateGpuMemory(info, &gpu)) return false;
    if (!InitParticles(info, allocator, gpu, name)) return false;
    if (!StartModules(info, gpu)) return false;
    if (!InitGpuBuffers(allocator, gpu, info)) return false;
    BindAttributes();
    BindModuleAttributes(info);
    ListEntries();
    CopyFirstEmitterValues(system.GetBufferCount());

    m_PreviousSetMatrix = m_SetMatrix;
    m_LocalMatrix = CalcLocalMatrix();
    m_IsInitialized = 1;
    return true;
}

bool System::InvokeEmitterInit(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info) {
    for (CallbackObject* pObj : m_EmitterInit) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_EmitterInit,
                                                &CallbackObject::OnEmitterInit, pEmitter, owner, info);
        if (!isGoing) return false;
    }
    return true;
}

bool System::InvokeEmitterModulesInit(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info) {
    for (CallbackObject* pObj : m_EmitterModulesInit) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_EmitterModulesInit,
                                                &CallbackObject::OnEmitterModulesInit, pEmitter, owner, info);
        if (!isGoing) return false;
    }
    return true;
}

bool System::InvokeEmitterStart(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info) {
    for (CallbackObject* pObj : m_EmitterStart) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_EmitterStart,
                                                &CallbackObject::OnEmitterStart, pEmitter, owner, info);
        if (!isGoing) return false;
    }
    return true;
}

void System::InvokeEmitterAttributeBind(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info) {
    for (CallbackObject* pObj : m_EmitterAttributeBind) {
        virtuals::CallBack(*pObj, virtuals::Callback_EmitterAttributeBind,
                          &CallbackObject::OnEmitterAttributeBind, pEmitter, owner, info);
    }
}

bool System::InvokeModuleCreate(Module* pModule, ModuleResource* pResource, ModuleCreateInfo& info) {
    for (CallbackObject* pObj : m_ModuleCreate) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_ModuleCreate,
                                                &CallbackObject::OnModuleCreate, pModule, pResource, info);
        if (!isGoing) return false;
    }
    return true;
}

bool System::InvokeModuleInit(Module* pModule, ModuleResource* pResource, ModuleInitInfo& info) {
    for (CallbackObject* pObj : m_ModuleInit) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_ModuleInit,
                                                &CallbackObject::OnModuleInit, pModule, pResource, info);
        if (!isGoing) return false;
    }
    return true;
}

bool System::InvokeModuleStart(Module* pModule, ModuleResource* pResource, ModuleStartInfo& info) {
    for (CallbackObject* pObj : m_ModuleStart) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_ModuleStart,
                                                &CallbackObject::OnModuleStart, pModule, pResource, info);
        if (!isGoing) return false;
    }
    return true;
}

void System::InvokeModuleAttributeBind(Module* pModule, ModuleResource* pResource, AttributeBindInfo& info) {
    for (CallbackObject* pObj : m_ModuleAttributeBind) {
        virtuals::CallBack(*pObj, virtuals::Callback_ModuleAttributeBind,
                          &CallbackObject::OnModuleAttributeBind, pModule, pResource, info);
    }
}

bool System::InvokeRendererCreate(Renderer* pRenderer, RendererModuleResource* pResource, RendererCreateInfo& info) {
    for (CallbackObject* pObj : m_RendererCreate) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_RendererCreate,
                                                &CallbackObject::OnRendererCreate, pRenderer, pResource, info);
        if (!isGoing) return false;
    }
    return true;
}

bool System::InvokeRendererInit(Renderer* pRenderer, RendererModuleResource* pResource, RendererInitInfo& info) {
    for (CallbackObject* pObj : m_RendererInit) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_RendererInit,
                                                &CallbackObject::OnRendererInit, pRenderer, pResource, info);
        if (!isGoing) return false;
    }
    return true;
}

bool System::InvokeRendererStart(Renderer* pRenderer, RendererModuleResource* pResource, RendererStartInfo& info) {
    for (CallbackObject* pObj : m_RendererStart) {
        const bool isGoing = virtuals::CallBack(*pObj, virtuals::Callback_RendererStart,
                                                &CallbackObject::OnRendererStart, pRenderer, pResource, info);
        if (!isGoing) return false;
    }
    return true;
}

void System::InvokeRendererAttributeBind(Renderer* pRenderer, RendererModuleResource* pResource,
                                         AttributeBindInfo& info) {
    for (CallbackObject* pObj : m_RendererAttributeBind) {
        virtuals::CallBack(*pObj, virtuals::Callback_RendererAttributeBind,
                          &CallbackObject::OnRendererAttributeBind, pRenderer, pResource, info);
    }
}

}  // namespace nn::vfx
