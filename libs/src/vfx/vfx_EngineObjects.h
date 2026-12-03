#pragma once

// What the engine's effect objects are, by the tables of their functions.
#include "engine/engine_Calls.h"
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"

namespace nn::vfx {

enum class EngineResourceKind {
    Particle,
    StripeA,   // three renderers of stripes (their names are not in the game's file)
    StripeB,
    StripeC,
    RadialBlur,   // gsys', as the next
    Volume,
    Other,   // nothing that draws
};

inline EngineResourceKind GetEngineResourceKind(const RendererResource& resource) {
    const void* pVirtuals = *reinterpret_cast<const void* const*>(&resource);
    const engine::Addresses& addresses = engine::GetAddresses();
    if (pVirtuals == addresses.pVfxParticleResource) return EngineResourceKind::Particle;
    if (pVirtuals == addresses.pVfxStripeAResource) return EngineResourceKind::StripeA;
    if (pVirtuals == addresses.pVfxStripeBResource) return EngineResourceKind::StripeB;
    if (pVirtuals == addresses.pVfxStripeCResource) return EngineResourceKind::StripeC;
    if (pVirtuals == addresses.pVfxRadialBlurResource) return EngineResourceKind::RadialBlur;
    if (pVirtuals == addresses.pVfxVolumeResource) return EngineResourceKind::Volume;
    return EngineResourceKind::Other;
}

/// The stripes' resources: the base and the variations are ParticleResource's
struct StripeAResource : public RendererResource {
    s8 variationIndex[ParticleResource::MaxVariations] = {};
    u8 reserved10[0x40 - 0x10] = {};
    ResourceArray<VariationRecord> variations{};
    ResourceArray<s8> vertexSlots{};      // in the vertex shader, by the variation; < 0: none
    ResourceArray<s8> drawBlockSlots{};
    u8 reserved88[0x90 - 0x88] = {};
    nn::gfx::BlendState blendState{};
    nn::gfx::DepthStencilState depthStencilState{};
    nn::gfx::RasterizerState rasterizerState{};
    u8 reserved104[4] = {};
    u64 viewBlockAlignment = 0;
    u8 reserved110[0x128 - 0x110] = {};
    AlignedSize gpuMemorySize{};   // of an emitter
};
static_assert(NN_OFFSETOF(StripeAResource, gpuMemorySize) == 0x128);
static_assert(NN_OFFSETOF(StripeAResource, variations) == 0x40);
static_assert(NN_OFFSETOF(StripeAResource, drawBlockSlots) == 0x70);
static_assert(NN_OFFSETOF(StripeAResource, blendState) == 0x90);
static_assert(NN_OFFSETOF(StripeAResource, viewBlockAlignment) == 0x108);

struct StripeBResource : public RendererResource {   // StripeC's too
    s8 variationIndex[ParticleResource::MaxVariations] = {};
    u8 reserved10[0x40 - 0x10] = {};
    ResourceArray<VariationRecord> variations{};
    ResourceArray<s8> stripeSlots{};      // in both shaders, by the variation; < 0: none
    u8 reserved70[0x78 - 0x70] = {};
    nn::gfx::BlendState blendState{};
    nn::gfx::DepthStencilState depthStencilState{};
    nn::gfx::RasterizerState rasterizerState{};
    u8 reservedEc[4] = {};
    u64 viewBlockAlignment = 0;
    u8 reservedF8[0x110 - 0xf8] = {};
    AlignedSize gpuMemorySize{};   // of an emitter
};
static_assert(NN_OFFSETOF(StripeBResource, gpuMemorySize) == 0x110);
static_assert(NN_OFFSETOF(StripeBResource, variations) == 0x40);
static_assert(NN_OFFSETOF(StripeBResource, blendState) == 0x78);
static_assert(NN_OFFSETOF(StripeBResource, viewBlockAlignment) == 0xf0);

/// gsys' resources
struct MeshResource : public RendererResource {
    s8 variationIndex[ParticleResource::MaxVariations] = {};
    u8 reserved10[0x38 - 0x10] = {};
    ResourceArray<VariationRecord> variations{};
    ResourceArray<VertexBufferSlot> particleBlocks{};
    Primitive* pPrimitive = nullptr;
    u8 reserved70[8] = {};
    nn::gfx::BlendState blendState{};
    nn::gfx::DepthStencilState depthStencilState{};
    nn::gfx::RasterizerState rasterizerState{};
    u8 reservedEc[4] = {};
    const s32* pDrawPass = nullptr;
};
static_assert(NN_OFFSETOF(MeshResource, variations) == 0x38);
static_assert(NN_OFFSETOF(MeshResource, particleBlocks) == 0x50);
static_assert(NN_OFFSETOF(MeshResource, pPrimitive) == 0x68);
static_assert(NN_OFFSETOF(MeshResource, blendState) == 0x78);
static_assert(NN_OFFSETOF(MeshResource, pDrawPass) == 0xf0);

/// The particles' resource and the stripes' begin with the same fields, up to the variations
inline const ParticleResource* GetCommonResource(const RendererResource& resource) {
    switch (GetEngineResourceKind(resource)) {
        case EngineResourceKind::Particle:
        case EngineResourceKind::StripeA:
        case EngineResourceKind::StripeB:
        case EngineResourceKind::StripeC:
            return static_cast<const ParticleResource*>(&resource);
        default:
            return nullptr;
    }
}

/// Whether its file's renderer can draw (every resource has the base's fields up to its data)
inline bool IsEngineResourceReady(const RendererResource& resource) {
    const RendererData* pData = static_cast<const ParticleResource&>(resource).pData;
    return pData != nullptr && (pData->flags & RendererData::Flag_Ready) != 0;
}

/// The draw pass in the resource's file
inline u32 GetEngineResourceType(const RendererResource& resource) {
    if (const ParticleResource* pCommon = GetCommonResource(resource)) return static_cast<u32>(pCommon->drawPass);
    switch (GetEngineResourceKind(resource)) {
        case EngineResourceKind::RadialBlur:
        case EngineResourceKind::Volume:
            return static_cast<u32>(*static_cast<const MeshResource&>(resource).pDrawPass);
        default:
            return 0;
    }
}

/// vfx_Renderer.cpp: the buffers of an emitter and its set
void BindEmitterC14Buffers(nn::gfx::CommandBuffer* pCmd, const RenderInfo& info, const VariationRecord& variation, s32 copy);

}  // namespace nn::vfx
