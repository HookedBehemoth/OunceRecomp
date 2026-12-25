// An emitter owner's setup (EmitterOwner::Init): what all emitters made from one part of an effect file share.
#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <vector>

#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_Channel.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/util/util_BitUtil.h"

namespace nn::vfx {
namespace {

// The resource slots' kinds in a compute shader
constexpr s32 SlotKind_Sampler = 2;
constexpr s32 SlotKind_ConstantBuffer = 3;
constexpr s32 SlotKind_StorageBuffer = 4;

constexpr std::string_view ComputeShaderName = "_0";

// The array of module or renderer resources: all null
template <typename T>
bool InitResourceArray(ResourceArray<T*>* pOut, LinearAllocator& allocator, s32 count) {
    T** ppItems = nullptr;
    if (count != 0) {
        ppItems = static_cast<T**>(allocator.Allocate(static_cast<u64>(count) * sizeof(T*), alignof(T*)));
        if (ppItems == nullptr) return false;
        std::fill_n(ppItems, count, nullptr);
    }
    pOut->pItems = ppItems;
    pOut->count = count;
    pOut->capacity = count;
    return true;
}

// A buffer of the compute shader: constant or storage
void FindBufferSlot(BufferSlots* pOut, const nn::gfx::Shader* pShader, std::string_view name) {
    for (const s32 kind : {SlotKind_ConstantBuffer, SlotKind_StorageBuffer}) {
        pOut->vertexSlot = FindComputeSlot(pShader, kind, name);
        if (pOut->vertexSlot < 0) continue;
        pOut->kind = static_cast<BufferKind>(kind);
        return;
    }
}

bool InitIndices(ResourceArray<u16>* pOut, LinearAllocator& allocator, s32 count) {
    u16* pIndices = nullptr;
    if (count != 0) {
        pIndices = static_cast<u16*>(allocator.Allocate(static_cast<u64>(count) * sizeof(u16), alignof(u16)));
        if (pIndices == nullptr) return false;
    }
    pOut->pItems = pIndices;
    pOut->count = count;
    pOut->capacity = count;
    return true;
}

// Every slot unused
void ResetVariation(ComputeVariation& variation) {
    variation.pShader = nullptr;
    variation.viewSlot = -1;
    variation.unk0cSlot = -1;
    variation.unk10 = 9;
    variation.unk14Slot = -1;
    variation.unk18 = 9;
    variation.unk1cSlot = -1;
    variation.unk20 = 9;
    variation.unk24Slot = -1;
    variation.unk28 = 9;
    variation.unk2cSlot = -1;
    variation.unk30 = 9;
    variation.unk34Slot = -1;
    variation.unk38 = 9;
    variation.textureCSlot = -1;
    std::fill(std::begin(variation.unk3dSlots), std::end(variation.unk3dSlots), static_cast<s8>(-1));
}

void SortByOrder(std::vector<ModuleResource*>& resources) {
    std::stable_sort(resources.begin(), resources.end(), [](const ModuleResource* pA, const ModuleResource* pB) {
        return pA->GetDesc()->GetOrder() < pB->GetDesc()->GetOrder();
    });
}

void AddBuffer(MemorySizeCounter& counter, const nn::gfx::Device* pDevice, s64 size, s32 copyCount) {
    const s64 total = CalcGpuBufferSize(pDevice, size, copyCount, EmitterBufferUsage);
    if (total != 0) counter.Add(static_cast<u64>(total), GetGpuBufferAlignment(pDevice, EmitterBufferUsage));
}

// What a list of modules or renderers takes: the pointers, and nine lists of indices
void AddItemLists(MemorySizeCounter& counter, s32 count) {
    counter.Add(static_cast<u64>(static_cast<s64>(count) * 8), 8);
    for (s32 i = 0; i < 9; ++i) counter.Add(static_cast<u64>(static_cast<s64>(count)), 1);
}

IndexSpan MakeSpan(u16* pIndices, s32 count) {
    IndexSpan span;
    span.pIndices = pIndices;
    span.count = count;
    return span;
}

}  // namespace

u64 EmitterOwner::CalcChannelId(std::string_view channel) const {
    char path[0x200] = {};
    char* pOut = std::copy_n(pName, nn::util::Min<u64>(nameLength, 0xff), path);
    *pOut++ = '/';
    pOut = std::copy(channel.begin(), channel.end(), pOut);
    return CalcNameHash(std::string_view(path, static_cast<usize>(pOut - path)));
}

template <typename T>
FindResult FindOwnerValue(const ParticleAttributeBuffer& attributes, u64 id, const T** ppOut, AttributeType type) {
    const void* pValue = nullptr;
    const FindResult result = attributes.FindValue(&pValue, id, type, 1);
    if (result == FindResult::Found) *ppOut = static_cast<const T*>(pValue);
    return result;
}

FindResult EmitterOwner::FindFloat(const f32** ppOut, std::string_view name) {
    return FindOwnerValue(attributes, CalcChannelId(name), ppOut, AttributeType::Float);
}

FindResult EmitterOwner::FindFloat2(const nn::util::Float2** ppOut, std::string_view name) {
    return FindOwnerValue(attributes, CalcChannelId(name), ppOut, AttributeType::Float2);
}

FindResult EmitterOwner::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return FindOwnerValue(attributes, CalcChannelId(name), ppOut, AttributeType::Float3);
}

FindResult EmitterOwner::FindInt(const s32** ppOut, std::string_view name) {
    return FindOwnerValue(attributes, CalcChannelId(name), ppOut, AttributeType::Int);
}

FindResult EmitterOwner::FindBool(const u8** ppOut, std::string_view name) {
    return FindOwnerValue(attributes, CalcChannelId(name), ppOut, AttributeType::Bool);
}

FindResult EmitterOwner::FindFloatChannel(FloatChannelRef* pOut, std::string_view name) {
    const AttributeChannel* pChannel = nullptr;
    const FindResult result = attributes.FindChannelEntry(&pChannel, CalcChannelId(name), AttributeType::Float, 1);
    if (result != FindResult::Found) return result;
    pOut->pAnimation = &pChannel->value.animation;
    ReadFloatRange(pOut->range, *pChannel->pDesc);
    return result;
}

FindResult EmitterOwner::FindIntChannel(IntChannelRef* pOut, std::string_view name) {
    const AttributeChannel* pChannel = nullptr;
    const FindResult result = attributes.FindChannelEntry(&pChannel, CalcChannelId(name), AttributeType::Int, 1);
    if (result != FindResult::Found) return result;
    pOut->pChannel = reinterpret_cast<const IntChannel*>(&pChannel->value.animation);
    ReadIntRange(pOut->range, *pChannel->pDesc);
    return result;
}

FindResult EmitterOwner::FindWritableFloat(f32** ppOut, std::string_view name) {
    void* pValue = nullptr;
    const FindResult result = attributes.FindWritableValue(&pValue, CalcChannelId(name), AttributeType::Float, 1);
    if (result == FindResult::Found) *ppOut = static_cast<f32*>(pValue);
    return result;
}

FindResult EmitterOwner::FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) {
    return attributes.FindParticleAttribute(pOut, CalcChannelId(name), AttributeType::Float);
}

FindResult EmitterOwner::FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) {
    return attributes.FindParticleAttribute(pOut, CalcChannelId(name), AttributeType::Int);
}

// A set's and a set owner's channel is named by itself (f_81271210, f_81272430: strncpy of 0x100 bytes)
u64 CalcSetChannelId(std::string_view channel) {
    const usize length = nn::util::Min<usize>(channel.size(), 0x100);
    const usize end = nn::util::Min<usize>(channel.substr(0, length).find('\0'), length);
    return CalcNameHash(channel.substr(0, end));
}

FindResult EmitterSetOwner::FindFloat(const f32** ppOut, std::string_view name) {
    return FindOwnerValue(attributes, CalcSetChannelId(name), ppOut, AttributeType::Float);
}

FindResult EmitterSetOwner::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return FindOwnerValue(attributes, CalcSetChannelId(name), ppOut, AttributeType::Float3);
}

FindResult EmitterSetOwner::FindInt(const s32** ppOut, std::string_view name) {
    return FindOwnerValue(attributes, CalcSetChannelId(name), ppOut, AttributeType::Int);
}

FindResult EmitterSetOwner::FindBool(const u8** ppOut, std::string_view name) {
    return FindOwnerValue(attributes, CalcSetChannelId(name), ppOut, AttributeType::Bool);
}

FindResult EmitterSetOwner::FindWritableFloat(f32** ppOut, std::string_view name) {
    void* pValue = nullptr;
    const FindResult result = attributes.FindWritableValue(&pValue, CalcSetChannelId(name), AttributeType::Float, 1);
    if (result == FindResult::Found) *ppOut = static_cast<f32*>(pValue);
    return result;
}

FindResult EmitterSetOwner::FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) {
    return attributes.FindParticleAttribute(pOut, CalcSetChannelId(name), AttributeType::Float);
}

FindResult EmitterSetOwner::FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) {
    return attributes.FindParticleAttribute(pOut, CalcSetChannelId(name), AttributeType::Int);
}

bool EmitterOwner::CalcChannelIds() {
    lifespanId = CalcChannelId("ParticleLifetime/ParticleLifespan");
    birthTimeId = CalcChannelId("BasicChannels/ParticleBirthTime");
    positionId = CalcChannelId("BasicChannels/ParticlePosition");
    directionId = CalcChannelId("BasicChannels/ParticleVelocity");
    deltaId = CalcChannelId("BasicChannels/ParticlePositionDelta");
    randomValueIds[0] = CalcChannelId("Randomness/ParticleRandomValueX");
    randomValueIds[1] = CalcChannelId("Randomness/ParticleRandomValueY");
    randomValueIds[2] = CalcChannelId("Randomness/ParticleRandomValueZ");
    randomValueIds[3] = CalcChannelId("Randomness/ParticleRandomValueW");
    emitterMatrixRowIds[0] = CalcChannelId("EmitterMatrixPerParticle/EmitterMatrixPerParticle0");
    emitterMatrixRowIds[1] = CalcChannelId("EmitterMatrixPerParticle/EmitterMatrixPerParticle1");
    emitterMatrixRowIds[2] = CalcChannelId("EmitterMatrixPerParticle/EmitterMatrixPerParticle2");
    randomMomentumId = CalcChannelId("RandomMomentum/RandomMomentum");
    return true;
}

// The values that emitters read: null when the file has none, unchanged when the search fails otherwise
bool EmitterOwner::FindValues() {
    const auto set = [](auto** ppOut, auto* pFound, FindResult result) {
        if (result == FindResult::Found) *ppOut = pFound;
        if (result == FindResult::NotFound) *ppOut = nullptr;
    };
    const auto findInt = [&](const s32** ppOut, std::string_view name) {
        const s32* pFound = nullptr;
        const FindResult result = FindInt(&pFound, name);
        set(ppOut, pFound, result);
    };
    const auto findBool = [&](const u8** ppOut, std::string_view name) {
        const u8* pFound = nullptr;
        const FindResult result = FindBool(&pFound, name);
        set(ppOut, pFound, result);
    };
    const auto findFloat = [&](const f32** ppOut, std::string_view name) {
        const f32* pFound = nullptr;
        const FindResult result = FindFloat(&pFound, name);
        set(ppOut, pFound, result);
    };
    const auto findFloat3 = [&](const nn::util::Float3** ppOut, std::string_view name) {
        const nn::util::Float3* pFound = nullptr;
        const FindResult result = FindFloat3(&pFound, name);
        set(ppOut, pFound, result);
    };
    findInt(&pFollowType, "ParticleFollowType/ParticleFollowType");
    findInt(&pTimeBasedStartFrame, "EmissionTimeBased/StartFrame");
    findInt(&pTimeBasedDuration, "EmissionTimeBased/EmissionDuration");
    findInt(&pDistanceBasedStartFrame, "EmissionDistanceBased/StartFrame");
    findInt(&pDistanceBasedDuration, "EmissionDistanceBased/EmissionDuration");
    findBool(&pIsRandomWidthUpdateEnabled, "EmitterTransform/IsRandomWidthUpdateEnabled");
    findBool(&pIsInfiniteLifespan, "ParticleLifetime/IsInfiniteLifespanEnabled");
    findFloat(&pLifespanRandom, "LifespanRandom");
    findFloat(&pTime, "BasicChannels/Time");
    findFloat(&pRandomMomentum, "RandomMomentum/RandomMomentum");
    findFloat(&pAirResistance, "Vfx2Physics/AirResistance");
    findFloat3(&pTransformScale, "EmitterTransform/EmitterTransformScale");
    findFloat3(&pTransformRotation, "EmitterTransform/EmitterTransformRotation");
    findFloat3(&pTransformRandomRotation, "EmitterTransform/EmitterTransformRandomRotation");
    findFloat3(&pTransformPosition, "EmitterTransform/EmitterTransformPosition");
    findFloat3(&pTransformRandomPosition, "EmitterTransform/EmitterTransformRandomPosition");
    return true;
}

// The longest a particle lives, by the particles' lifespan channel
s32 EmitterOwner::CalcLifespan() const {
    const u64 id = CalcChannelId("ParticleLifetime/ParticleLifespan");
    const AttributeLayout& layout = pState->particleLayout;
    for (s32 i = 0; i < layout.count; ++i) {
        if (layout[i]->id == id) return GetMaxInt(*layout[i]);
    }
    return 1;
}

// How many particle records an emitter needs
s32 EmitterOwner::CalcParticleCapacity(s32 lifespan) const {
    std::vector<ModuleResource*> changing, counting;
    for (s32 i = 0; i < moduleResources.count; ++i) {
        ModuleResource* pResource = moduleResources.pItems[i];
        if (pResource->HasParticleCountChange()) changing.push_back(pResource);
        if (pResource->HasMaxParticleCount()) counting.push_back(pResource);
    }
    SortByOrder(changing);
    SortByOrder(counting);

    MaxParticleArgs args;
    args.pOwner = this;
    args.lifespan = lifespan;
    for (const ModuleResource* pResource : changing) args.isRateIgnored |= pResource->IsRateIgnored() ? 1 : 0;
    s32 count = 0;
    for (const ModuleResource* pResource : counting) count += pResource->CalcMaxParticleCount(args);
    for (const ModuleResource* pResource : changing) count = pResource->ChangeMaxParticleCount(args, count);
    return count;
}

s32 EmitterOwner::CountListEntries() const {
    s32 count = 0;
    for (s32 i = 0; i < moduleResources.count; ++i) count += moduleResources.pItems[i]->GetListEntryCount();
    for (s32 i = 0; i < rendererResources.count; ++i) count += rendererResources.pItems[i]->GetListEntryCount();
    return count;
}

// As Emitter::InitParticleCapacity: a compute emitter's particles come in whole groups
s32 EmitterOwner::CalcEmitterParticleCount() const {
    if (pState->calcType != EmitterCalcType_Compute) return particleCapacity;
    const s32 group = nn::util::math::abs(computeGroupSize);
    return nn::util::AlignUp(particleCapacity, static_cast<usize>(group));
}

// What an emitter takes: itself, and what Emitter::Init allocates
AlignedSize EmitterOwner::CalcMemorySize() const {
    const EmitterOwnerState& state = *pState;
    const s32 emitterChannels = state.emitterLayout.count;
    const s32 particleChannels = state.particleLayout.count;
    MemorySizeCounter counter;
    counter.Add(sizeof(Emitter), 0x10);
    if (emitterChannels != 0) counter.Add(static_cast<u64>(emitterChannels) * sizeof(AttributeChannel), 8);
    if (particleChannels != 0) counter.Add(static_cast<u64>(particleChannels) * sizeof(AttributeChannel), 8);
    counter.Add(static_cast<u64>(static_cast<s64>(listEntryCount) * 0x10), 8);
    if (emitterChannels != 0) {
        if (state.emitterRecordSize != 0) counter.Add(static_cast<u64>(static_cast<s64>(state.emitterRecordSize)), 0x10);
        const AlignedSize extra =
            CalcRecordMemorySize(state.emitterLayout, MakeSpan(indices258.pItems, indices258.count));
        counter.Add(extra.size, extra.alignment);
    }
    AddItemLists(counter, moduleResources.count);
    for (s32 i = 0; i < moduleResources.count; ++i) {
        const AlignedSize size = moduleResources.pItems[i]->GetModuleSize();
        counter.Add(size.size, size.alignment);
    }
    AddItemLists(counter, rendererResources.count);
    for (s32 i = 0; i < rendererResources.count; ++i) {
        const AlignedSize size = rendererResources.pItems[i]->GetRendererSize();
        counter.Add(size.size, size.alignment);
        const s32 modules = rendererResources.pItems[i]->GetModuleCount();
        for (s32 k = 0; k < 13; ++k) counter.Add(static_cast<u64>(static_cast<s64>(modules)), 1);   // its lists
    }

    const s32 count = CalcEmitterParticleCount();
    if (count >= 1) {
        counter.Add(static_cast<u64>(count) * sizeof(u64), 8);
        counter.Add(static_cast<u64>(count) * sizeof(ParticleLifeSlot), 4);
        counter.Add(static_cast<u64>(count) * sizeof(ParticleCpuSlot), 4);
        if (particleChannels != 0 && state.calcType == EmitterCalcType_Cpu) {
            counter.Add(static_cast<u64>(static_cast<s64>(state.particleRecordSize) * count), 0x10);
        }
    }
    if (particleChannels != 0) {
        const AlignedSize extra =
            CalcRecordMemorySize(state.particleLayout, MakeSpan(indices270.pItems, indices270.count));
        counter.Add(extra.size, extra.alignment);
    }
    counter.Add(static_cast<u64>(static_cast<s64>(count) * static_cast<s64>(sizeof(LiveListEntry))), 4);
    return counter.Get();
}

// As Emitter::AllocateGpuMemory
AlignedSize EmitterOwner::CalcGpuMemorySize(const nn::gfx::Device* pDevice, s32 bufferCount) const {
    const s32 count = CalcEmitterParticleCount();
    MemorySizeCounter counter;
    AddBuffer(counter, pDevice, static_cast<s64>(pState->particleRecordSize) * count,
              pState->calcType == EmitterCalcType_Cpu ? bufferCount : 1);
    for (s32 i = 0; i < rendererResources.count; ++i) {
        const AlignedSize size = rendererResources.pItems[i]->GetGpuMemorySize();
        if (size.size != 0) counter.Add(size.size, size.alignment);
    }
    AddBuffer(counter, pDevice, EmitterBlock::BlockSize, bufferCount);
    AddBuffer(counter, pDevice, pState->emitterRecordSize, bufferCount);
    AddBuffer(counter, pDevice, static_cast<s64>(count) * static_cast<s64>(sizeof(LiveListEntry)), bufferCount);
    return counter.Get();
}

// The compute shader, when the effect file has one
bool EmitterOwner::InitComputeShader(const EmitterOwnerInitInfo& info, LinearAllocator& allocator) {
    if (pState->shaderCount < 1) return true;
    auto** ppShaders = static_cast<const nn::gfx::Shader**>(allocator.Allocate(sizeof(void*), 8));
    if (ppShaders == nullptr) return false;
    computeShaders.pItems = ppShaders;
    computeShaders.count = 1;
    computeShaders.capacity = 1;
    computeShaders.isFreeNeeded = 0;
    computeShaders.isSetUp = 1;

    const u64 hash = CalcNameHash(ComputeShaderName);
    s32 index = 0;
    while (index < pState->shaderCount && pState->pShaderNameHashes[index] != hash) ++index;
    if (index == pState->shaderCount) return false;
    if (ComputeShaderName != pState->ppShaderNames[index]) return false;
    ResourceList<u64> keys;
    keys.pItems = pState->pShaderKeys;
    keys.count = pState->shaderCount;
    keys.stride = pState->shaderKeyStride;
    const nn::gfx::Shader* pShader = FindComputeShader(*pSetOwner, keys[index]);
    if (pShader != nullptr) {
        ppShaders[0] = pShader;
        computeGroupSize = GetComputeGroupSize(pShader);
    }

    auto* pVariation = static_cast<ComputeVariation*>(allocator.Allocate(sizeof(ComputeVariation), 8));
    if (pVariation == nullptr) return false;
    computeVariations.pItems = pVariation;
    computeVariations.count = 1;
    computeVariations.capacity = 1;
    ResetVariation(*pVariation);
    computeVariations.isFreeNeeded = 0;
    computeVariations.isSetUp = 1;
    pVariation->pShader = pShader;
    pVariation->viewSlot = FindComputeSlot(pShader, SlotKind_ConstantBuffer, "NnVfx3ViewParam");
    viewBlockAlignment = GetGpuBufferAlignment(info.pContext->pDevice, OwnerBufferUsage);
    pVariation->textureCSlot = FindComputeSlot(pShader, SlotKind_Sampler, "NnVfx3SamplerCurlNoiseTexture");
    return true;
}

// The owner's own values, and their GPU buffer
bool EmitterOwner::InitValues(const EmitterOwnerInitInfo& info, LinearAllocator& allocator, std::string_view name) {
    if (!attributes.IsEmpty()) {
        const s32 size = pState->ownerRecordSize;
        void* pMemory = allocator.Allocate(static_cast<u64>(static_cast<s64>(size)), 0x10);
        if (pMemory == nullptr) return false;
        pValueMemory = static_cast<u8*>(pMemory);
        valueMemorySize = static_cast<u64>(static_cast<s64>(size));
        AttributeBufferInitInfo init;
        init.pOwner = this;
        init.pCurveFunctions = info.pCurveFunctions;
        init.userData = info.pContext->userData;
        init.pResource = info.pResource;
        if (!attributes.InitRecords(allocator, pValueMemory, valueMemorySize, pState->ownerLayout, size, init, 1, name)) {
            return false;
        }
    }
    if (attributes.size == 0) return true;
    const nn::gfx::Device* pDevice = info.pContext->pDevice;
    GpuHeap& heap = *info.pContext->pGpuHeap;
    const s64 size = CalcGpuBufferSize(pDevice, static_cast<s64>(attributes.size), 1, OwnerBufferUsage);
    const s64 offset = heap.Allocate(static_cast<u64>(size), GetGpuBufferAlignment(pDevice, OwnerBufferUsage));
    if (offset < 0) return false;
    bufferPoolOffset = offset;
    bufferPoolSize = static_cast<u64>(size);
    isInPool = 1;
    nn::gfx::MemoryPool* pPool = heap.GetMemoryPool();
    const u32 poolType = heap.GetMemoryPoolType();
    buffer.Init(pDevice, pPool, poolType, bufferPoolOffset, attributes.size, 1, OwnerBufferUsage);
    return true;
}

bool EmitterOwner::CreateModules(const EmitterOwnerInitInfo& info, LinearAllocator& allocator, s32 count,
                                 std::string_view name) {
    if (!InitResourceArray(&moduleResources, allocator, count)) {
        return false;
    }
    moduleResources.isFreeNeeded = 0;
    moduleResources.isSetUp = 1;
    ModuleResourceInitInfo init;
    init.pContext = info.pContext;
    init.pGpuInfo = info.pGpuInfo;
    init.pOwner = this;
    init.pIsEndless = &isEndless;
    init.pIsEndlessIgnored = &isEndlessIgnored;
    init.pIsFinishedByStop = &isFinishedByStop;
    init.userData = info.userData;
    s32 index = 0;
    for (s32 i = 0; i < pState->moduleNames.count; ++i) {
        const char* pModuleName = pState->moduleNames[i];
        if (!info.pFactory->IsModule(pModuleName)) continue;
        ModuleResource* pResource = info.pFactory->CreateModule(info.pContext, pModuleName, this, info.pGpuInfo, name);
        moduleResources.pItems[index++] = pResource;
        if (pResource == nullptr || !pResource->Init(pModuleName, init)) return false;
    }
    return true;
}

bool EmitterOwner::CreateRenderers(const EmitterOwnerInitInfo& info, LinearAllocator& allocator, s32 count,
                                   std::string_view name) {
    if (!InitResourceArray(&rendererResources, allocator, count)) {
        return false;
    }
    rendererResources.isFreeNeeded = 0;
    rendererResources.isSetUp = 1;
    RendererResourceInitInfo init;
    init.pContext = info.pContext;
    init.pFactory = info.pFactory;
    init.pGpuInfo = info.pGpuInfo;
    init.pOwner = this;
    init.userData = info.userData;
    s32 index = 0;
    for (s32 i = 0; i < pState->rendererNames.count; ++i) {
        const char* pRendererName = pState->rendererNames[i];
        if (!info.pFactory->IsRenderer(pRendererName)) continue;
        RendererResource* pResource =
            info.pFactory->CreateRenderer(info.pContext, pRendererName, info.pGpuInfo, name);
        rendererResources.pItems[index++] = pResource;
        if (pResource == nullptr || !pResource->Init(pRendererName, init)) return false;
    }
    return true;
}

bool EmitterOwner::CopyIndices(const EmitterOwnerInitInfo& info, LinearAllocator& allocator) {
    if (!InitIndices(&indices258, allocator, info.pIndices258->count)) return false;
    indices258.isFreeNeeded = 0;
    indices258.isSetUp = 1;
    if (!InitIndices(&indices270, allocator, info.pIndices270->count)) return false;
    indices270.isFreeNeeded = 0;
    indices270.isSetUp = 1;
    nn::util::CopyMemory(indices258.pItems, info.pIndices258->pIndices,
                         static_cast<u64>(indices258.count) * sizeof(u16));
    nn::util::CopyMemory(indices270.pItems, info.pIndices270->pIndices,
                         static_cast<u64>(indices270.count) * sizeof(u16));
    return true;
}

void EmitterOwner::CopyFirstValues() {
    if (!buffer.IsValid()) return;
    u8* pMapped = static_cast<u8*>(buffer.GetBuffer().Map());
    if (attributes.recordCount < 2) {
        nn::util::CopyMemory(pMapped, attributes.pData, attributes.size);
    } else if (attributes.dirtyBegin <= attributes.dirtyEnd) {
        const u64 offset = attributes.stride * static_cast<u64>(static_cast<s64>(attributes.dirtyBegin));
        nn::util::CopyMemory(pMapped + offset, attributes.pData + offset,
                             attributes.stride * static_cast<u64>(attributes.dirtyEnd - attributes.dirtyBegin + 1));
    }
    buffer.Release();
}

void EmitterOwner::FindComputeBuffers() {
    if (computeShaders.count == 0 || computeShaders.pItems[0] == nullptr) return;
    const nn::gfx::Shader* pShader = computeShaders.pItems[0];
    FindBufferSlot(&computeSetOwnerSlots, pShader, "NnVfx3EmitterSetResourceChannel");
    FindBufferSlot(&computeSetSlots, pShader, "NnVfx3EmitterSetInstanceChannel");
    FindBufferSlot(&computeRingSlots, pShader, "NnVfx3EmitterResourceChannel");
    FindBufferSlot(&computeEmitterSlots, pShader, "NnVfx3EmitterInstanceChannel");
    FindBufferSlot(&computeBlockSlots, pShader, "NnVfx3EmitterInstanceNativeChannel");
    FindBufferSlot(&computeBuffer288Slots, pShader, "NnVfx3ParticleChannel");
}

void EmitterOwner::Finalize(const EmitterOwnerFinalizeInfo& info) {
    InitContext& context = *info.pContext;
    Heap& heap = *context.GetHostHeap();
    const ModuleFinalizeInfo moduleInfo{info.pContext, info.userData};
    if (moduleResources.isSetUp == 1) {
        for (s32 i = 0; i < moduleResources.count; ++i) {
            ModuleResource* pResource = moduleResources.pItems[i];
            if (pResource == nullptr) continue;
            pResource->Finalize(moduleInfo);
            heap.Free(pResource);
        }
        moduleResources.isSetUp = 0;
        moduleResources.pItems = nullptr;
        moduleResources.count = 0;
        moduleResources.capacity = 0;
    }
    const RendererFinalizeInfo rendererInfo{info.pContext, this, info.userData};
    if (rendererResources.isSetUp == 1) {
        for (s32 i = 0; i < rendererResources.count; ++i) {
            RendererResource* pResource = rendererResources.pItems[i];
            if (pResource == nullptr) continue;
            pResource->Finalize(rendererInfo);
            heap.Free(pResource);
        }
        rendererResources.isSetUp = 0;
        rendererResources.pItems = nullptr;
        rendererResources.count = 0;
        rendererResources.capacity = 0;
    }
    if (buffer.IsValid()) buffer.Finalize();
    if (isInPool & 1) {
        context.pGpuHeap->Free(bufferPoolOffset);
        isInPool = 0;
        bufferPoolOffset = 0;
        bufferPoolSize = 0;
    }
    if (computeShaders.isSetUp == 1) {
        computeShaders.isSetUp = 0;
        computeShaders.pItems = nullptr;
        computeShaders.count = 0;
        computeShaders.capacity = 0;
    }
    if (attributes.IsValid()) attributes.Reset();
    if (valueMemorySize != 0) {
        pValueMemory = nullptr;
        valueMemorySize = 0;
    }
    if (computeVariations.isSetUp == 1) {
        computeVariations.isSetUp = 0;
        computeVariations.pItems = nullptr;
        computeVariations.count = 0;
        computeVariations.capacity = 0;
    }
    if (indices258.isSetUp == 1) {
        indices258.isSetUp = 0;
        indices258.pItems = nullptr;
        indices258.count = 0;
        indices258.capacity = 0;
    }
    if (indices270.isSetUp == 1) {
        indices270.isSetUp = 0;
        indices270.pItems = nullptr;
        indices270.count = 0;
        indices270.capacity = 0;
    }
    memorySize = {};
    gpuMemorySize = {};
    isSetUp = 0;
    pState = nullptr;
    pSetOwner = nullptr;
}

bool EmitterOwner::Init(const EmitterOwnerState& state, const EmitterOwnerInitInfo& info, std::string_view name) {
    pState = &state;
    const std::string_view ownName = state.pName;
    pName = ownName.data();
    nameLength = ownName.size();
    pSetOwner = info.pSetOwner;
    LinearAllocator allocator;
    if (info.memorySize != 0) allocator.Init(info.pMemory, info.memorySize);
    if (!attributes.InitChannels(allocator, state.ownerLayout, name)) return false;

    s32 moduleCount = 0;
    for (s32 i = 0; i < state.moduleNames.count; ++i) moduleCount += info.pFactory->IsModule(state.moduleNames[i]);
    s32 rendererCount = 0;
    for (s32 i = 0; i < state.rendererNames.count; ++i) rendererCount += info.pFactory->IsRenderer(state.rendererNames[i]);

    if (!InitComputeShader(info, allocator)) return false;
    if (!InitValues(info, allocator, name)) return false;
    if (!CreateModules(info, allocator, moduleCount, name)) return false;
    particleLifespan = CalcLifespan();
    particleCapacity = CalcParticleCapacity(particleLifespan);
    if (!CreateRenderers(info, allocator, rendererCount, name)) return false;
    if (!CopyIndices(info, allocator)) return false;
    CopyFirstValues();
    FindComputeBuffers();
    if (!FindValues() || !CalcChannelIds()) return false;
    listEntryCount = CountListEntries();
    memorySize = CalcMemorySize();
    gpuMemorySize = CalcGpuMemorySize(info.pContext->pDevice, info.pGpuInfo->bufferCount);
    isSetUp = 1;
    return true;
}

}  // namespace nn::vfx
