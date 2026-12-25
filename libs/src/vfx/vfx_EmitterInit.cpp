// An emitter's setup (Emitter::Init, vfx_emitter_init): its modules and renderers, its memory, its first values.
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_EmitterInit.h"

#include <algorithm>
#include <cstdlib>
#include <string>

#include "nn/util/util_Memory.h"
#include "nn/util/util_BitUtil.h"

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
    list.isFreeNeeded = 0;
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
    std::fill_n(ppItems, nn::util::Max(count, 0), nullptr);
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
    return nn::util::AlignUp(size, static_cast<usize>(alignment)) * copyCount;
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

FindResult ParticleAttributeBuffer::FindChannelEntry(const AttributeChannel** ppOut, u64 id, AttributeType type,
                                                     s32 kind) const {
    if (isChannelTableReady != 1) return FindResult::NotFound;
    const AttributeChannel* pBegin = pChannels;
    const AttributeChannel* pEnd = pBegin + channelCount;
    const AttributeChannel* pChannel =
        std::lower_bound(pBegin, pEnd, id, [](const AttributeChannel& a, u64 b) { return a.id > b; });
    if (pChannel == pEnd || pChannel->id != id) return FindResult::NotFound;
    const AttributeChannelDesc& desc = *pChannel->pDesc;
    if (desc.GetKind() < kind) return FindResult::WrongKind;
    if (desc.GetType() != type) return FindResult::WrongType;
    *ppOut = pChannel;
    return FindResult::Found;
}

FindResult ParticleAttributeBuffer::FindValue(const void** ppOut, u64 id, AttributeType type, s32 kind) const {
    const AttributeChannel* pChannel = nullptr;
    const FindResult result = FindChannelEntry(&pChannel, id, type, kind);
    if (result != FindResult::Found) return result;
    if (pChannel->value.pValue == nullptr) return FindResult::NotFound;
    *ppOut = pChannel->value.pValue;
    return FindResult::Found;
}

// f_812f07b0: a value the caller writes is copied to the GPU from then on, so its bytes join the dirty range
FindResult ParticleAttributeBuffer::FindWritableValue(void** ppOut, u64 id, AttributeType type, s32 kind) {
    const AttributeChannel* pChannel = nullptr;
    const FindResult result = FindChannelEntry(&pChannel, id, type, kind);
    if (result != FindResult::Found) return result;
    if (pChannel->value.pValue == nullptr) return FindResult::NotFound;
    *ppOut = const_cast<void*>(pChannel->value.pValue);
    const u32 begin = pChannel->pDesc->GetOffset();
    dirtyByteBegin = nn::util::Min(dirtyByteBegin, begin);
    dirtyByteEnd = nn::util::Max(dirtyByteEnd, begin + CalcRecordSize(pChannel->pDesc->GetType()));
    return FindResult::Found;
}

FindResult ParticleAttributeBuffer::FindFloat(const f32** ppOut, u64 id) const {
    const void* pValue = nullptr;
    const FindResult result = FindValue(&pValue, id, AttributeType::Float, 1);
    if (result == FindResult::Found) *ppOut = static_cast<const f32*>(pValue);
    return result;
}

FindResult ParticleAttributeBuffer::FindParticleAttribute(ParticleAttributeRef* pOut, u64 id, AttributeType type) {
    if (isChannelTableReady != 1) return FindResult::NotFound;
    AttributeChannel* pEnd = pChannels + channelCount;
    AttributeChannel* pChannel =
        std::lower_bound(pChannels, pEnd, id, [](const AttributeChannel& a, u64 b) { return a.id > b; });
    if (pChannel == pEnd || pChannel->id != id) return FindResult::NotFound;
    const AttributeChannelDesc& desc = *pChannel->pDesc;
    if (desc.GetType() != type) return FindResult::WrongType;
    pOut->pBuffer = this;
    pOut->offset = desc.GetOffset();
    pOut->unk10 = desc.GetUnk27();
    pOut->source = ParticleAttributeSource(0);
    return FindResult::Found;
}

FindResult Emitter::FindChannel(const AttributeChannel** ppOut, u64 id, AttributeType type) const {
    for (const ParticleAttributeBuffer* pBuffer : {m_pParticleAttributes, m_pEmitterValueAttributes}) {
        if (pBuffer == nullptr) continue;
        const FindResult result = pBuffer->FindChannelEntry(ppOut, id, type);
        if (result != FindResult::NotFound) return result;
    }
    if (m_pInitOwner == nullptr) return FindResult::NotFound;
    return m_pInitOwner->attributes.FindChannelEntry(ppOut, id, type);
}

FindResult Emitter::FindParticleInt(ParticleAttributeRef* pOut, u64 id) {
    for (ParticleAttributeBuffer* pBuffer : {m_pParticleAttributes, m_pEmitterValueAttributes}) {
        if (pBuffer == nullptr) continue;
        const FindResult result = pBuffer->FindParticleAttribute(pOut, id, AttributeType::Int);
        if (result != FindResult::NotFound) return result;
    }
    if (m_pInitOwner == nullptr) return FindResult::NotFound;
    return const_cast<EmitterOwner*>(m_pInitOwner)->attributes.FindParticleAttribute(pOut, id, AttributeType::Int);
}

u64 Emitter::CalcChannelId(std::string_view name) const { return m_pInitOwner->CalcChannelId(name); }

template <typename T, typename ParentFn>
FindResult FindEmitterValue(const ParticleAttributeBuffer* pPrimary, const ParticleAttributeBuffer* pSecondary,
                            const EmitterOwner* pOwner, const T** ppOut, std::string_view name, AttributeType type,
                            ParentFn parentFn) {
    if (pOwner == nullptr) return FindResult::NotFound;
    const u64 id = pOwner->CalcChannelId(name);
    const void* pValue = nullptr;
    for (const ParticleAttributeBuffer* pBuffer : {pPrimary, pSecondary}) {
        if (pBuffer == nullptr) continue;
        const FindResult result = pBuffer->FindValue(&pValue, id, type, 1);
        if (result == FindResult::Found) {
            *ppOut = static_cast<const T*>(pValue);
            return FindResult::Found;
        }
        if (result != FindResult::NotFound) return result;
    }
    return (const_cast<EmitterOwner*>(pOwner)->*parentFn)(ppOut, name);
}

FindResult Emitter::FindFloat(const f32** ppOut, std::string_view name) {
    return FindEmitterValue(m_pParticleAttributes, m_pEmitterValueAttributes, m_pInitOwner, ppOut, name,
                            AttributeType::Float, &ValueSource::FindFloat);
}

FindResult Emitter::FindFloat2(const nn::util::Float2** ppOut, std::string_view name) {
    return FindEmitterValue(m_pParticleAttributes, m_pEmitterValueAttributes, m_pInitOwner, ppOut, name,
                            AttributeType::Float2, &EmitterOwner::FindFloat2);
}

FindResult Emitter::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return FindEmitterValue(m_pParticleAttributes, m_pEmitterValueAttributes, m_pInitOwner, ppOut, name,
                            AttributeType::Float3, &ValueSource::FindFloat3);
}

FindResult Emitter::FindInt(const s32** ppOut, std::string_view name) {
    return FindEmitterValue(m_pParticleAttributes, m_pEmitterValueAttributes, m_pInitOwner, ppOut, name,
                            AttributeType::Int, &ValueSource::FindInt);
}

FindResult Emitter::FindBool(const u8** ppOut, std::string_view name) {
    return FindEmitterValue(m_pParticleAttributes, m_pEmitterValueAttributes, m_pInitOwner, ppOut, name,
                            AttributeType::Bool, &ValueSource::FindBool);
}

FindResult Emitter::FindWritableFloat(f32** ppOut, std::string_view name) {
    if (m_pInitOwner == nullptr) return FindResult::NotFound;
    const u64 id = m_pInitOwner->CalcChannelId(name);
    void* pValue = nullptr;
    for (ParticleAttributeBuffer* pBuffer : {m_pParticleAttributes, m_pEmitterValueAttributes}) {
        if (pBuffer == nullptr) continue;
        const FindResult result = pBuffer->FindWritableValue(&pValue, id, AttributeType::Float, 1);
        if (result == FindResult::Found) {
            *ppOut = static_cast<f32*>(pValue);
            return FindResult::Found;
        }
        if (result != FindResult::NotFound) return result;
    }
    return const_cast<EmitterOwner*>(m_pInitOwner)->FindWritableFloat(ppOut, name);
}

namespace {

// The particle values', then the emitter values'
template <typename T>
FindResult FindWritableValueOf(T** ppOut, const EmitterOwner* pOwner, ParticleAttributeBuffer* pParticles,
                               ParticleAttributeBuffer* pValues, std::string_view name, AttributeType type) {
    if (pOwner == nullptr) return FindResult::NotFound;
    const u64 id = pOwner->CalcChannelId(name);
    void* pValue = nullptr;
    FindResult result = FindResult::NotFound;
    for (ParticleAttributeBuffer* pBuffer : {pParticles, pValues}) {
        if (pBuffer == nullptr) continue;
        result = pBuffer->FindWritableValue(&pValue, id, type, 1);
        if (result == FindResult::Found) {
            *ppOut = static_cast<T*>(pValue);
            return result;
        }
        if (result != FindResult::NotFound) return result;
    }
    return result;
}

}  // namespace

FindResult Emitter::FindWritableFloat2(nn::util::Float2** ppOut, std::string_view name) {
    return FindWritableValueOf(ppOut, m_pInitOwner, m_pParticleAttributes, m_pEmitterValueAttributes, name,
                               AttributeType::Float2);
}

FindResult Emitter::FindWritableFloat4(nn::util::Float4** ppOut, std::string_view name) {
    return FindWritableValueOf(ppOut, m_pInitOwner, m_pParticleAttributes, m_pEmitterValueAttributes, name,
                               AttributeType::Float4);
}

FindResult Emitter::FindParticleValue(ParticleAttributeRef* pOut, std::string_view name, AttributeType type) {
    if (m_pInitOwner == nullptr) return FindResult::NotFound;
    const u64 id = m_pInitOwner->CalcChannelId(name);
    for (ParticleAttributeBuffer* pBuffer : {m_pParticleAttributes, m_pEmitterValueAttributes}) {
        if (pBuffer == nullptr) continue;
        const FindResult result = pBuffer->FindParticleAttribute(pOut, id, type);
        if (result != FindResult::NotFound) return result;
    }
    return const_cast<EmitterOwner*>(m_pInitOwner)->attributes.FindParticleAttribute(pOut, id, type);
}

FindResult Emitter::FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) {
    if (m_pInitOwner == nullptr) return FindResult::NotFound;
    const u64 id = m_pInitOwner->CalcChannelId(name);
    for (ParticleAttributeBuffer* pBuffer : {m_pParticleAttributes, m_pEmitterValueAttributes}) {
        if (pBuffer == nullptr) continue;
        const FindResult result = pBuffer->FindParticleAttribute(pOut, id, AttributeType::Float);
        if (result != FindResult::NotFound) return result;
    }
    return const_cast<EmitterOwner*>(m_pInitOwner)->FindParticleFloat(pOut, name);
}

FindResult Emitter::FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) {
    if (m_pInitOwner == nullptr) return FindResult::NotFound;
    const u64 id = m_pInitOwner->CalcChannelId(name);
    for (ParticleAttributeBuffer* pBuffer : {m_pParticleAttributes, m_pEmitterValueAttributes}) {
        if (pBuffer == nullptr) continue;
        const FindResult result = pBuffer->FindParticleAttribute(pOut, id, AttributeType::Int);
        if (result != FindResult::NotFound) return result;
    }
    return const_cast<EmitterOwner*>(m_pInitOwner)->FindParticleInt(pOut, name);
}

FindResult Emitter::FindRendererValue(const void** ppOut, const RendererData& renderer, std::string_view name,
                                      AttributeType type) const {
    std::string channel(renderer.pTypeName);
    channel.append("/").append(name);
    const u64 id = m_pOwner->CalcChannelId(channel);
    for (const ParticleAttributeBuffer* pValues : {&m_AttributeBuffer, &m_EmitterAttributes, &m_pOwner->attributes}) {
        const FindResult result = pValues->FindValue(ppOut, id, type, 1);
        if (result != FindResult::NotFound) return result;
    }
    return FindResult::NotFound;   // (the set's owner, which the game asks last, has no values of a renderer)
}

FindResult Emitter::FindRendererFloat(const f32** ppOut, const RendererData& renderer, std::string_view name) const {
    const void* pValue = nullptr;
    const FindResult result = FindRendererValue(&pValue, renderer, name, AttributeType::Float);
    if (result == FindResult::Found) *ppOut = static_cast<const f32*>(pValue);
    return result;
}

FindResult Emitter::FindRendererInt(const s32** ppOut, const RendererData& renderer, std::string_view name) const {
    const void* pValue = nullptr;
    const FindResult result = FindRendererValue(&pValue, renderer, name, AttributeType::Int);
    if (result == FindResult::Found) *ppOut = static_cast<const s32*>(pValue);
    return result;
}

FindResult Emitter::FindRendererBool(const u8** ppOut, const RendererData& renderer, std::string_view name) const {
    const void* pValue = nullptr;
    const FindResult result = FindRendererValue(&pValue, renderer, name, AttributeType::Bool);
    if (result == FindResult::Found) *ppOut = static_cast<const u8*>(pValue);
    return result;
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
    init.userData = info.event.pContext->userData;
    init.pResource = info.event.pResource;
    return m_EmitterAttributes.InitRecords(allocator, m_pEmitterValueMemory, static_cast<u64>(m_EmitterValueMemorySize),
                                           m_pOwnerState->emitterLayout, m_pOwnerState->emitterRecordSize, init, 1,
                                           name);
}

bool Emitter::CreateModules(const EmitterInitInfo& info, LinearAllocator& allocator) {
    const s32 count = m_pInitOwner->moduleResources.count;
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
    create.pResource = info.event.pResource;
    create.pSystem = info.event.pSystem;
    create.pEmitterSet = info.event.pEmitterSet;
    create.pEmitter = this;
    create.userData = info.event.userData;
    create.pAllocator = &allocator;
    for (s32 i = 0; i < count; ++i) {
        ModuleResource* pResource = m_pInitOwner->moduleResources.pItems[i];
        if (pResource == nullptr) return false;
        Module* pModule = pResource->CreateModule(create);
        if (pModule == nullptr) return false;
        const_cast<Module**>(m_ppModules)[i] = pModule;
        if (!info.event.pSystem->InvokeModuleCreate(pModule, pResource, create)) return false;
    }
    return !HasNull(m_ppModules, m_ModuleCount);
}

bool Emitter::CreateRenderers(const EmitterInitInfo& info, LinearAllocator& allocator) {
    RendererCreateInfo create;
    create.pContext = info.event.pContext;
    create.pResource = info.event.pResource;
    create.pSystem = info.event.pSystem;
    create.pGpuInfo = &info.event.pSystem->GpuInfoRef();
    create.pEmitterSet = info.event.pEmitterSet;
    create.pEmitter = this;
    create.userData = info.event.userData;
    create.pAllocator = &allocator;

    const s32 count = m_pInitOwner->rendererResources.count;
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
        RendererResource* pResource = m_pInitOwner->rendererResources.pItems[i];
        if (pResource == nullptr) return false;
        Renderer* pRenderer = pResource->CreateRenderer(create);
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
        else FindFloat3(ppOut, name);
    };
    if (owner.pFollowType != nullptr) m_pFollowType = owner.pFollowType;
    else FindInt(&m_pFollowType, "ParticleFollowType/ParticleFollowType");
    findFloat3(&m_pScale, owner.pTransformScale, "EmitterTransform/EmitterTransformScale");
    findFloat3(&m_pRotate, owner.pTransformRotation, "EmitterTransform/EmitterTransformRotation");
    findFloat3(&m_pRotateRandomRange, owner.pTransformRandomRotation, "EmitterTransform/EmitterTransformRandomRotation");
    findFloat3(&m_pTranslate, owner.pTransformPosition, "EmitterTransform/EmitterTransformPosition");
    findFloat3(&m_pTranslateRandomRange, owner.pTransformRandomPosition,
               "EmitterTransform/EmitterTransformRandomPosition");
    if (owner.pIsRandomWidthUpdateEnabled != nullptr) m_pIsRandomWidthUpdateEnabled = owner.pIsRandomWidthUpdateEnabled;
    else FindBool(&m_pIsRandomWidthUpdateEnabled, "EmitterTransform/IsRandomWidthUpdateEnabled");
}

// Sorts the modules and the renderers, and asks them for their events
void Emitter::CollectEvents() {
    Module** ppModules = const_cast<Module**>(m_ppModules);
    Renderer** ppRenderers = const_cast<Renderer**>(m_ppRenderers);
    std::stable_sort(ppModules, ppModules + m_ModuleCount,
                     [](const Module* pA, const Module* pB) {
                         return pA->GetPriority() < pB->GetPriority();
                     });
    std::stable_sort(ppRenderers, ppRenderers + m_RendererCount,
                     [](const Renderer* pA, const Renderer* pB) {
                         return pA->GetPriority() < pB->GetPriority();
                     });
    m_ModuleEventMask = 0;
    m_RendererEventMask = 0;
    for (s32 i = 0; i < m_ModuleCount; ++i) m_ModuleEventMask |= m_ppModules[i]->CollectEvents();
    for (s32 i = 0; i < m_RendererCount; ++i) m_RendererEventMask |= m_ppRenderers[i]->CollectEvents();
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
        init.userData = info.event.userData;
        init.pIsFadingIn = &m_IsFadingIn;
        init.pIsEmissionStopped = &m_IsEmissionStopped;
        if (!pModule->OnInit(init)) return false;
        if (!system.InvokeModuleInit(pModule, pModule->GetResource(), init)) return false;
    }
    for (s32 i = 0; i < m_RendererCount; ++i) {
        Renderer* pRenderer = m_ppRenderers[i];
        if (!pRenderer->HasEvent(ModuleEvent_Init)) continue;
        RendererInitInfo init;
        init.pContext = info.event.pContext;
        init.pSystem = info.event.pSystem;
        init.pEmitterSet = info.event.pEmitterSet;
        init.pEmitter = this;
        init.userData = info.event.userData;
        if (!pRenderer->OnInit(init)) return false;
        if (!system.InvokeRendererInit(pRenderer, pRenderer->GetResource(), init)) return false;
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
    else FindBool(&m_pIsInfiniteLifespan, "ParticleLifetime/IsInfiniteLifespanEnabled");

    const s32* pTimeStart = owner.pTimeBasedStartFrame;
    if (pTimeStart == nullptr) FindInt(&pTimeStart, "EmissionTimeBased/StartFrame");
    const s32* pTimeDuration = owner.pTimeBasedDuration;
    if (pTimeDuration == nullptr) FindInt(&pTimeDuration, "EmissionTimeBased/EmissionDuration");
    const s32* pDistanceStart = owner.pDistanceBasedStartFrame;
    if (pDistanceStart == nullptr) FindInt(&pDistanceStart, "EmissionDistanceBased/StartFrame");
    const s32* pDistanceDuration = owner.pDistanceBasedDuration;
    if (pDistanceDuration == nullptr) FindInt(&pDistanceDuration, "EmissionDistanceBased/EmissionDuration");

    s32 start, duration;
    if (pTimeStart == nullptr || pTimeDuration == nullptr) {
        start = *pDistanceStart;
        duration = *pDistanceDuration;
    } else if (pDistanceStart == nullptr || pDistanceDuration == nullptr) {
        start = *pTimeStart;
        duration = *pTimeDuration;
    } else {
        start = nn::util::Max(*pTimeStart, *pDistanceStart);
        duration = nn::util::Max(*pTimeDuration, *pDistanceDuration);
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
        const s32 group = nn::util::math::abs(m_pInitOwner->computeGroupSize);
        m_ComputeParticleCount = nn::util::AlignUp(m_ComputeParticleCount, static_cast<usize>(group));
    }
}

bool Emitter::AllocateGpuMemory(const EmitterInitInfo& info, EmitterGpuMemory* pOut) {
    const InitContext& context = *info.event.pContext;
    const nn::gfx::Device* pDevice = context.pDevice;
    const s32 bufferCount = info.event.pSystem->GetBufferCount();
    MemorySizeCounter counter;
    const s64 particleSize = static_cast<s64>(m_pOwnerState->particleRecordSize) * m_ComputeParticleCount;
    AddBuffer(counter, pDevice, particleSize, IsCpuEmitter() ? bufferCount : 1);
    for (s32 i = 0; i < m_pInitOwner->rendererResources.count; ++i) {
        const AlignedSize size = m_pInitOwner->rendererResources.pItems[i]->GetGpuMemorySize();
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
    const s64 offset = heap.Allocate(total.size, total.alignment);
    if (offset < 0) return false;
    nn::gfx::MemoryPool* pPool = heap.GetMemoryPool();
    const u32 poolType = heap.GetMemoryPoolType();
    m_OwnGpuBuffer.Init(pDevice, pPool, poolType, offset, total.size, 1, EmitterBufferUsage);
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
    init.userData = info.event.pContext->userData;
    init.pResource = info.event.pResource;
    return m_AttributeBuffer.InitRecords(allocator, pRecords, static_cast<u64>(size), m_pOwnerState->particleLayout,
                                         stride, init, count, name);
}

bool Emitter::StartModules(const EmitterInitInfo& info, EmitterGpuMemory& gpu) {
    System& system = *info.event.pSystem;
    bool isEmissionReplaced = false;
    for (s32 i = 0; i < m_ModuleCount; ++i) isEmissionReplaced |= m_ppModules[i]->IsEmissionReplaced() ? 1 : 0;
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        Module* pModule = m_ppModules[i];
        if (!pModule->HasEvent(ModuleEvent_Start)) continue;
        ModuleStartInfo start;
        start.pContext = info.event.pContext;
        start.pSystem = info.event.pSystem;
        start.pEmitterSet = info.event.pEmitterSet;
        start.pEmitter = this;
        start.pAttributes = &m_AttributeBuffer;
        start.userData = info.event.userData;
        start.isEmissionReplaced = isEmissionReplaced;
        if (!pModule->OnStart(start)) return false;
        if (!system.InvokeModuleStart(pModule, pModule->GetResource(), start)) return false;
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
        start.userData = info.event.userData;
        start.pGpuAllocator = &gpu.allocator;
        start.pGpuMemory = gpu.pMapped;
        start.gpuAddress = gpu.address;
        start.gpuOffset = info.gpuOffset;
        if (!pRenderer->OnStart(start)) return false;

        RendererSecondStartInfo second;
        second.pContext = info.event.pContext;
        second.pSystem = info.event.pSystem;
        second.pEmitterSet = info.event.pEmitterSet;
        second.pEmitter = this;
        second.pAttributes = &m_AttributeBuffer;
        second.pRenderer = pRenderer;
        second.userData = info.event.userData;
        if (!pRenderer->StartModules(second)) return false;
        if (!system.InvokeRendererStart(pRenderer, pRenderer->GetResource(), start)) return false;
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
    FindWritableFloat(&m_pTimeChannel, "BasicChannels/Time");
    if (!m_AttributeBuffer.IsValid()) return;
    const EmitterOwner& owner = *m_pOwner;
    ParticleAttributeBuffer& attributes = m_AttributeBuffer;
    attributes.FindChannel(&m_RecordLifespan, owner.lifespanId, AttributeType::Int, 1);
    SetSlotAttribute(&m_LifespanAttribute, attributes, ParticleAttributeSource_Lifespan);
    attributes.FindChannel(&m_RecordBirthTime, owner.birthTimeId, AttributeType::Float, 1);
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

    attributes.FindChannel(&m_RecordPosition, owner.positionId, AttributeType::Float3, 1);
    SetSlotAttribute(&m_PositionAttribute, attributes, ParticleAttributeSource_Position);
    attributes.FindChannel(&m_RecordSlot0c, owner.directionId, AttributeType::Float3, 1);
    SetSlotAttribute(&m_DirectionAttribute, attributes, ParticleAttributeSource_Velocity);
    attributes.FindChannel(&m_RecordSlot28, owner.deltaId, AttributeType::Float3, 1);
    SetSlotAttribute(&m_DeltaAttribute, attributes, ParticleAttributeSource_LastDelta);
    attributes.FindChannel(&m_RecordSlot18, owner.randomValueIds[0], AttributeType::Float, 1);
    SetSlotAttribute(&m_Random0Attribute, attributes, ParticleAttributeSource_Random0);
    attributes.FindChannel(&m_RecordSlot1c, owner.randomValueIds[1], AttributeType::Float, 1);
    SetSlotAttribute(&m_Random1Attribute, attributes, ParticleAttributeSource_Random1);
    attributes.FindChannel(&m_RecordSlot20, owner.randomValueIds[2], AttributeType::Float, 1);
    SetSlotAttribute(&m_Random2Attribute, attributes, ParticleAttributeSource_Random2);
    attributes.FindChannel(&m_RecordSlot24, owner.randomValueIds[3], AttributeType::Float, 1);
    SetSlotAttribute(&m_Random3Attribute, attributes, ParticleAttributeSource_Random3);
    attributes.FindChannel(&m_EmitterMatrixRow0Attribute, owner.emitterMatrixRowIds[0], AttributeType::Float4, 1);
    attributes.FindChannel(&m_EmitterMatrixRow1Attribute, owner.emitterMatrixRowIds[1], AttributeType::Float4, 1);
    attributes.FindChannel(&m_EmitterMatrixRow2Attribute, owner.emitterMatrixRowIds[2], AttributeType::Float4, 1);
    attributes.FindChannel(&m_RandomMomentumAttribute, owner.randomMomentumId, AttributeType::Float, 1);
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
        bind.userData = info.event.userData;
        return bind;
    };
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        Module* pModule = m_ppModules[i];
        if (!pModule->HasEvent(ModuleEvent_AttributeBind)) continue;
        AttributeBindInfo bind = makeInfo();
        pModule->OnAttributeBind(bind);
        system.InvokeModuleAttributeBind(pModule, pModule->GetResource(), bind);
    }
    for (s32 i = 0; i < m_RendererCount; ++i) {
        Renderer* pRenderer = m_ppRenderers[i];
        if (!pRenderer->HasEvent(ModuleEvent_AttributeBind)) continue;
        AttributeBindInfo bind = makeInfo();
        pRenderer->OnAttributeBind(bind);
        system.InvokeRendererAttributeBind(pRenderer, pRenderer->GetResource(), bind);
    }
    EmitterEventInfo event = info.event;
    system.InvokeEmitterAttributeBind(this, *m_pInitOwner, event);
}

void Emitter::ListEntries() {
    const s32 capacity = m_pInitOwner->listEntryCount;
    if (capacity == 0) return;
    s32 count = 0;
    for (s32 i = 0; i < m_ModuleCount && count < capacity; ++i) {
        count += m_ppModules[i]->ListEntries(m_pListEntries + count);
    }
    for (s32 i = 0; i < m_RendererCount && count < capacity; ++i) {
        count += m_ppRenderers[i]->ListEntries(m_pListEntries + count);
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
        if (!pObj->OnEmitterInit(pEmitter, owner, info)) return false;
    }
    return true;
}

bool System::InvokeEmitterModulesInit(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info) {
    for (CallbackObject* pObj : m_EmitterModulesInit) {
        if (!pObj->OnEmitterModulesInit(pEmitter, owner, info)) return false;
    }
    return true;
}

bool System::InvokeEmitterStart(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info) {
    for (CallbackObject* pObj : m_EmitterStart) {
        if (!pObj->OnEmitterStart(pEmitter, owner, info)) return false;
    }
    return true;
}

void System::InvokeEmitterAttributeBind(Emitter* pEmitter, const EmitterOwner& owner, EmitterEventInfo& info) {
    for (CallbackObject* pObj : m_EmitterAttributeBind) {
        pObj->OnEmitterAttributeBind(pEmitter, owner, info);
    }
}

bool System::InvokeModuleCreate(Module* pModule, ModuleResource* pResource, ModuleCreateInfo& info) {
    for (CallbackObject* pObj : m_ModuleCreate) {
        if (!pObj->OnModuleCreate(pModule, pResource, info)) return false;
    }
    return true;
}

bool System::InvokeModuleInit(Module* pModule, ModuleResource* pResource, ModuleInitInfo& info) {
    for (CallbackObject* pObj : m_ModuleInit) {
        if (!pObj->OnModuleInit(pModule, pResource, info)) return false;
    }
    return true;
}

bool System::InvokeModuleStart(Module* pModule, ModuleResource* pResource, ModuleStartInfo& info) {
    for (CallbackObject* pObj : m_ModuleStart) {
        if (!pObj->OnModuleStart(pModule, pResource, info)) return false;
    }
    return true;
}

void System::InvokeModuleAttributeBind(Module* pModule, ModuleResource* pResource, AttributeBindInfo& info) {
    for (CallbackObject* pObj : m_ModuleAttributeBind) {
        pObj->OnModuleAttributeBind(pModule, pResource, info);
    }
}

bool System::InvokeDrawModuleCreate(DrawModule* pModule, DrawModuleResource* pResource, DrawModuleCreateInfo& info) {
    for (CallbackObject* pObj : m_DrawModuleCreate) {
        if (!pObj->OnDrawModuleCreate(pModule, pResource, info)) return false;
    }
    return true;
}

void System::InvokeEmitterSetDestroy(EmitterSet* pEmitterSet, const EmitterSetDestroyInfo& info) {
    for (CallbackObject* pObj : m_EsetDestroy) pObj->OnEmitterSetDestroy(pEmitterSet, info);
}

void System::InvokeEmitterDestroy(Emitter* pEmitter, const EmitterDestroyInfo& info) {
    for (CallbackObject* pObj : m_EmitterDestroy) pObj->OnEmitterDestroy(pEmitter, info);
}

void System::InvokeModuleDestroy(Module* pModule, const ModuleDestroyInfo& info) {
    for (CallbackObject* pObj : m_ModuleDestroy) pObj->OnModuleDestroy(pModule, info);
}

void System::InvokeRendererDestroy(Renderer* pRenderer, const ModuleDestroyInfo& info) {
    for (CallbackObject* pObj : m_RendererDestroy) pObj->OnRendererDestroy(pRenderer, info);
}

void System::InvokeDrawModuleDestroy(DrawModule* pModule, const ModuleDestroyInfo& info) {
    for (CallbackObject* pObj : m_DrawModuleDestroy) pObj->OnDrawModuleDestroy(pModule, info);
}

bool System::InvokeRendererCreate(Renderer* pRenderer, RendererResource* pResource, RendererCreateInfo& info) {
    for (CallbackObject* pObj : m_RendererCreate) {
        if (!pObj->OnRendererCreate(pRenderer, pResource, info)) return false;
    }
    return true;
}

bool System::InvokeRendererInit(Renderer* pRenderer, RendererResource* pResource, RendererInitInfo& info) {
    for (CallbackObject* pObj : m_RendererInit) {
        if (!pObj->OnRendererInit(pRenderer, pResource, info)) return false;
    }
    return true;
}

bool System::InvokeRendererStart(Renderer* pRenderer, RendererResource* pResource, RendererStartInfo& info) {
    for (CallbackObject* pObj : m_RendererStart) {
        if (!pObj->OnRendererStart(pRenderer, pResource, info)) return false;
    }
    return true;
}

void System::InvokeRendererAttributeBind(Renderer* pRenderer, RendererResource* pResource,
                                         AttributeBindInfo& info) {
    for (CallbackObject* pObj : m_RendererAttributeBind) {
        pObj->OnRendererAttributeBind(pRenderer, pResource, info);
    }
}

}  // namespace nn::vfx
