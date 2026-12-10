// The stripes' renderer resources: the states, the variations and the textures as the particles' (ShaderResourceBase),
// the stripes' own slots and values, and the memory their renderers need.

#include "nn/util/util_MinMax.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_System.h"
#include "vfx_RendererResources.h"

namespace nn::vfx {
namespace {

constexpr s32 SlotKind_StorageBuffer = 4;
constexpr u32 StripeBufferUsage = 0x40;

// Found: the value; not found: none; of another type: as it was
template <typename T>
void Keep(FindResult result, T** ppOut, T* pValue) {
    if (result == FindResult::Found) *ppOut = pValue;
    if (result == FindResult::NotFound) *ppOut = nullptr;
}

#define NN_VFX_FIND(kind, member, name)                         \
    do {                                                        \
        std::remove_reference_t<decltype(member)> pValue = nullptr; \
        Keep(Find##kind(&pValue, name), &member, pValue);       \
    } while (false)

// One s8 slot per variation
bool InitSlotArray(ResourceArray<s8>* pArray, Allocator& allocator, s32 count) {
    return InitArray(pArray, allocator, count, alignof(s8));
}

void FreeSlotArray(ResourceArray<s8>* pArray, Heap& heap) {
    if (pArray->isSetUp != 1) return;
    if (pArray->pItems != nullptr) heap.Free(pArray->pItems);
    *pArray = {};
}

s32 GetIntValue(RendererResource& resource, std::string_view name) {
    const s32* pValue = nullptr;
    resource.FindInt(&pValue, name);
    return *pValue;
}

}  // namespace

// ---- StripeAResource ----------------------------------------------------------------------------------------------

bool StripeAResource::Init(const char* pName, RendererResourceInitInfo& info) {
    const auto& data = *reinterpret_cast<const RendererData*>(pName);
    const nn::gfx::Device* pDevice = info.pContext->pDevice;
    InitBase(data, info);
    if (!InitStates(&states, info)) return false;
    const s32 count = data.variations.count;
    if (count > 0) {
        if (!InitVariationArray(data, info)) return false;
        if (!InitSlotArray(&vertexSlots, *info.pContext->GetHostHeap(), count)) return false;
        if (!InitSlotArray(&drawBlockSlots, *info.pContext->GetHostHeap(), count)) return false;
        for (s32 i = 0; i < count; ++i) {
            if (!InitVariation(i, data, info, &viewBlockAlignment)) return false;
            const nn::gfx::Shader* pShader = variations.pItems[i].pShader;
            if (pShader == nullptr) continue;
            vertexSlots.pItems[i] =
                FindShaderSlot(pShader, nn::gfx::ShaderStage_Vertex, SlotKind_StorageBuffer, "NnVfx3StripeAnchorPoint");
            drawBlockSlots.pItems[i] =
                FindShaderSlot(pShader, nn::gfx::ShaderStage_Vertex, SlotKind_StorageBuffer, "NnVfx3StripeInfo");
        }
    }
    if (!ShareTextures(data, info)) return false;
    if (!FindValues()) return false;

    // The points: one per particle, one more for a connection to the emitter, and the divisions between them
    s32 pointCount = GetOwner()->particleCapacity;
    const s32 connectionType = GetIntValue(*this, "ConnectionType");
    const s32 divisionCount = GetIntValue(*this, "NumberOfDivisions");
    if (static_cast<u32>(connectionType - 1) < 2) pointCount += 1;
    pointCount = pointCount + (pointCount - 1) * divisionCount;

    MemorySizeCounter cpu;
    cpu.Add(0x400, 0x10);
    cpu.Add(static_cast<u64>(static_cast<s64>(pointCount) * 100), 4);
    cpu.Add(static_cast<u64>(static_cast<s64>(pointCount) * 100), 4);
    rendererSize = cpu.Get();

    const s32 bufferCount = info.pGpuInfo->bufferCount;
    const u64 alignment = GetGpuBufferAlignment(pDevice, StripeBufferUsage);
    MemorySizeCounter gpu;
    gpu.Add(static_cast<u64>(CalcGpuBufferSize(pDevice, static_cast<s64>(pointCount) * 3 * 0x20, bufferCount,
                                               StripeBufferUsage)),
            alignment);
    gpu.Add(static_cast<u64>(CalcGpuBufferSize(pDevice, 0x10, 2, StripeBufferUsage)), alignment);
    gpuMemorySize = gpu.Get();

    isReady = 1;
    return true;
}

bool StripeAResource::FindValues() {
    NN_VFX_FIND(Int, pCalculationType, "CalculationType");
    NN_VFX_FIND(Int, pOptionType, "OptionType");
    NN_VFX_FIND(Int, pTexturingType, "TexturingType");
    NN_VFX_FIND(Int, pDivisionCount, "NumberOfDivisions");
    NN_VFX_FIND(Int, pConnectionType, "ConnectionType");
    NN_VFX_FIND(Int, pStripeLength, "StripeLength");
    NN_VFX_FIND(Bool, pIsPerfectlyFollowEmitterEnabled, "IsPerfectlyFollowEmitterEnabled");
    NN_VFX_FIND(Float, pStartingPointAlpha, "StartingPointAlpha");
    NN_VFX_FIND(Float, pEndPointAlpha, "EndPointAlpha");
    NN_VFX_FIND(Float3, pScale, "ParticleScaleBasic/ParticleScaleBaseValue");
    NN_VFX_FIND(Float3, pScaleRandomness, "ParticleScaleBasic/ParticleScaleRandomness");
    return true;
}

void StripeAResource::Finalize(const RendererFinalizeInfo& info) {
    isReady = 0;
    Heap& heap = *info.pContext->GetHostHeap();
    FinalizeBase(&states, info);
    FreeSlotArray(&vertexSlots, heap);
    FreeSlotArray(&drawBlockSlots, heap);
}

// ---- StripeBResource (B and C) ------------------------------------------------------------------------------------

bool StripeBResource::InitStripe(const RendererData& data, const RendererResourceInitInfo& info,
                                 bool (StripeBResource::*findValues)(), u64 rendererBaseSize, u64 pointSize,
                                 bool shortenToLifespan) {
    const nn::gfx::Device* pDevice = info.pContext->pDevice;
    InitBase(data, info);
    if (!InitStates(&states, info)) return false;
    const s32 count = data.variations.count;
    if (count > 0) {
        if (!InitVariationArray(data, info)) return false;
        if (!InitSlotArray(&stripeSlots, *info.pContext->GetHostHeap(), count)) return false;
        for (s32 i = 0; i < count; ++i) {
            if (!InitVariation(i, data, info, &viewBlockAlignment)) return false;
            const nn::gfx::Shader* pShader = variations.pItems[i].pShader;
            if (pShader == nullptr) continue;
            stripeSlots.pItems[i] =
                FindShaderSlot(pShader, nn::gfx::ShaderStage_Vertex, SlotKind_StorageBuffer, "NnVfx3StripeAnchorPoint");
        }
    }
    if (!ShareTextures(data, info)) return false;
    if (!(this->*findValues)()) return false;

    // A stripe per particle that lives as long as the stripe and the particle; its points, and the divisions between
    const EmitterOwner& owner = *GetOwner();
    s32 length = GetIntValue(*this, "StripeLength");
    const s32 divisionCount = GetIntValue(*this, "NumberOfDivisions");
    const s32 lifespan = owner.particleLifespan;
    if (shortenToLifespan) length = nn::util::Min(length, lifespan);
    const s32 stripeCount = owner.CalcParticleCapacity(length + lifespan);

    MemorySizeCounter cpu;
    cpu.Add(rendererBaseSize, 0x10);
    cpu.Add(static_cast<u64>(static_cast<s64>(stripeCount) * 0x50), 8);
    for (s32 i = 0; i < stripeCount; ++i) cpu.Add(static_cast<u64>(static_cast<s64>(length) * pointSize), 4);
    rendererSize = cpu.Get();

    const s64 vertexCount = length + static_cast<s64>(divisionCount) * (length - 1);
    gpuMemorySize.size = static_cast<u64>(CalcGpuBufferSize(pDevice, (vertexCount * 0x30 + 0x30) * stripeCount,
                                                            info.pGpuInfo->bufferCount, StripeBufferUsage));
    gpuMemorySize.alignment = GetGpuBufferAlignment(pDevice, StripeBufferUsage);

    isReady = 1;
    return true;
}

void StripeBResource::Finalize(const RendererFinalizeInfo& info) {
    isReady = 0;
    Heap& heap = *info.pContext->GetHostHeap();
    FinalizeBase(&states, info);
    FreeSlotArray(&stripeSlots, heap);
}

bool StripeB2Resource::Init(const char* pName, RendererResourceInitInfo& info) {
    return InitStripe(*reinterpret_cast<const RendererData*>(pName), info,
                      static_cast<bool (StripeBResource::*)()>(&StripeB2Resource::FindValues), 0x310, 0x3c, false);
}

bool StripeB2Resource::FindValues() {
    NN_VFX_FIND(Int, pCalculationType, "CalculationType");
    NN_VFX_FIND(Int, pOptionType, "OptionType");
    NN_VFX_FIND(Int, pDivisionCount, "NumberOfDivisions");
    NN_VFX_FIND(Int, pStripeLength, "StripeLength");
    NN_VFX_FIND(Bool, pIsPerfectlyFollowEmitterEnabled, "IsPerfectlyFollowEmitterEnabled");
    NN_VFX_FIND(Float, pInitialRateOfHistory, "InitialRateOfHistory");
    NN_VFX_FIND(Float, pDirectionChangeRatio, "DirectionChangeRatio");
    NN_VFX_FIND(Float, pHistoryAirResistance, "HistoryAirResistance");
    NN_VFX_FIND(Float3, pScale, "ParticleScaleBasic/ParticleScaleBaseValue");
    NN_VFX_FIND(Float3, pScaleRandomness, "ParticleScaleBasic/ParticleScaleRandomness");
    NN_VFX_FIND(Float3, pHistoryChangePeriod, "HistoryChangePeriod");
    NN_VFX_FIND(Float3, pHistoryAcceleration, "HistoryAcceleration");
    return true;
}

bool StripeCResource::Init(const char* pName, RendererResourceInitInfo& info) {
    return InitStripe(*reinterpret_cast<const RendererData*>(pName), info,
                      static_cast<bool (StripeBResource::*)()>(&StripeCResource::FindValues), 0x2e0, 0x2c, true);
}

bool StripeCResource::FindValues() {
    NN_VFX_FIND(Int, pCalculationType, "CalculationType");
    NN_VFX_FIND(Int, pOptionType, "OptionType");
    NN_VFX_FIND(Int, pDivisionCount, "NumberOfDivisions");
    NN_VFX_FIND(Int, pStripeLength, "StripeLength");
    NN_VFX_FIND(Bool, pIsPerfectlyFollowEmitterEnabled, "IsPerfectlyFollowEmitterEnabled");
    NN_VFX_FIND(Float3, pScale, "ParticleScaleBasic/ParticleScaleBaseValue");
    NN_VFX_FIND(Float3, pScaleRandomness, "ParticleScaleBasic/ParticleScaleRandomness");
    return true;
}

}  // namespace nn::vfx
