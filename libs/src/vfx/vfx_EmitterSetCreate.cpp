// How an effect set is made (EmitterSet::Create, vfx_eset_create): one block of CPU memory for itself and its emitters,
// the GPU memory of both, the emitters' objects, and the first values.
#include <algorithm>
#include <memory>
#include <new>

#include "nn/gfx/gfx_Buffer.h"
#include "nn/util/util_BitUtil.h"
#include "nn/vfx/vfx_EmitterInit.h"

namespace nn::vfx {
namespace {

u64 CalcSetChannelId(const EmitterSetOwner* pOwner, std::string_view channel) {
    char path[0x200] = {};
    char* pOut = std::copy_n(pOwner->pName, std::min<u64>(pOwner->nameLength, 0xff), path);
    *pOut++ = '/';
    pOut = std::copy(channel.begin(), channel.end(), pOut);
    return CalcNameHash(std::string_view(path, static_cast<usize>(pOut - path)));
}

template <typename T>
FindResult FindSetValue(const ParticleAttributeBuffer* pAttributes, const EmitterSetOwner* pOwner, const T** ppOut,
                        std::string_view name, AttributeType type) {
    if (pAttributes == nullptr || pOwner == nullptr) return FindResult::NotFound;
    const void* pValue = nullptr;
    const FindResult result = pAttributes->FindValue(&pValue, CalcSetChannelId(pOwner, name), type, 1);
    if (result == FindResult::Found) *ppOut = static_cast<const T*>(pValue);
    return result;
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
      m_IsFirstCalc(1),
      m_IsEmissionStopped(1),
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
    m_Value4c0 = -1;
    m_Value4c8 = 0;
}

FindResult EmitterSet::FindFloat(const f32** ppOut, std::string_view name) {
    return FindSetValue(m_pValueAttributes, m_pValueOwner, ppOut, name, AttributeType_Float);
}

FindResult EmitterSet::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return FindSetValue(m_pValueAttributes, m_pValueOwner, ppOut, name, AttributeType_Float3);
}

FindResult EmitterSet::FindInt(const s32** ppOut, std::string_view name) {
    return FindSetValue(m_pValueAttributes, m_pValueOwner, ppOut, name, AttributeType_Int);
}

FindResult EmitterSet::FindBool(const u8** ppOut, std::string_view name) {
    return FindSetValue(m_pValueAttributes, m_pValueOwner, ppOut, name, AttributeType_Bool);
}

FindResult EmitterSet::FindWritableFloat(f32** ppOut, std::string_view name) {
    if (m_pValueAttributes == nullptr || m_pValueOwner == nullptr) return FindResult::NotFound;
    void* pValue = nullptr;
    const FindResult result =
        m_pValueAttributes->FindWritableValue(&pValue, CalcSetChannelId(m_pValueOwner, name), AttributeType_Float, 1);
    if (result == FindResult::Found) *ppOut = static_cast<f32*>(pValue);
    return result;
}

FindResult EmitterSet::FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) {
    if (m_pValueAttributes == nullptr || m_pValueOwner == nullptr) return FindResult::NotFound;
    return m_pValueAttributes->FindParticleAttribute(pOut, CalcSetChannelId(m_pValueOwner, name), AttributeType_Float);
}

FindResult EmitterSet::FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) {
    if (m_pValueAttributes == nullptr || m_pValueOwner == nullptr) return FindResult::NotFound;
    return m_pValueAttributes->FindParticleAttribute(pOut, CalcSetChannelId(m_pValueOwner, name), AttributeType_Int);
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
    m_IsEmitterSlotsFreeNeeded = 0;
    m_IsEmitterSlotsReady = 1;
    if (!CreateList(&m_ppAllEmitters, allocator, count)) return false;
    m_AllEmitterCount = count;
    m_AllEmitterCapacity = count;
    m_IsEmitterListReady = 1;
    m_IsEmitterListFreeNeeded = 0;
    if (!CreateList(&m_ppDrawOrder, allocator, count)) return false;
    m_DrawOrderSize = count;
    m_DrawOrderCapacity = count;
    m_IsDrawOrderReady = 1;
    m_IsDrawOrderFreeNeeded = 0;
    if (!CreateList(&m_ppEmitters, allocator, count)) return false;
    m_EmittersSize = count;
    m_EmittersCapacity = count;
    m_IsEmittersReady = 1;
    m_IsEmittersFreeNeeded = 0;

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
    auto* pMemory = static_cast<u8*>(info.pContext->pSetHeap->Allocate(total.size, total.alignment));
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
        void* pPool = heap.GetMemoryPool();
        const u32 poolType = heap.GetMemoryPoolType();
        m_EmitterGpuBuffer.Init(pDevice, pPool, poolType, m_EmitterGpuPoolOffset, total.size, 1, EmitterBufferUsage, {});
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
    m_Handle = -1;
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
    m_Value4c0 = info.unk28;
    m_GroupIndex = info.groupIndex;
    m_OccluderCull = owner.isOccluderCulled & 1;
    m_Alive = 1;
    m_IsInitPending = 1;
    m_pSetupMemory = allocator.GetMemory() + allocator.GetUsedSize();
    m_SetupMemorySize = allocator.GetSize() - allocator.GetUsedSize();
    m_Value4b8 = info.unk38;
    return true;
}

}  // namespace nn::vfx
