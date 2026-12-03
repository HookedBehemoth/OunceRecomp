#pragma once

// The renderers' resources, and which renderer one is for.
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_Resource.h"

namespace nn::vfx {

enum class RendererKind : u64 {   // the type in the file
    Particle = 0xbf374c673874f3e1,
    StripeA = 0x31af0b30cc4431a4,   // three renderers of stripes (their names are not in the game's file)
    StripeB = 0xb3a97066caca4aaa,
    StripeC = 0xe5925121064ecda0,
    RadialBlur = 0x2022e21131631201,   // gsys', as the next
    Volume = 0x1289b0bedd097f91,
    Other = 0,   // nothing that draws
};

/// Its data in the file (every resource has the base's fields up to it)
inline const RendererData* GetRendererData(const RendererResource& resource) {
    return static_cast<const ParticleResource&>(resource).pData;
}

inline RendererKind GetRendererKind(const RendererResource& resource) {
    const RendererData* pData = GetRendererData(resource);
    if (pData == nullptr) return RendererKind::Other;
    const auto kind = static_cast<RendererKind>(pData->typeId);
    switch (kind) {
        case RendererKind::Particle:
        case RendererKind::StripeA:
        case RendererKind::StripeB:
        case RendererKind::StripeC:
        case RendererKind::RadialBlur:
        case RendererKind::Volume: return kind;
        default: return RendererKind::Other;
    }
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
    switch (GetRendererKind(resource)) {
        case RendererKind::Particle:
        case RendererKind::StripeA:
        case RendererKind::StripeB:
        case RendererKind::StripeC:
            return static_cast<const ParticleResource*>(&resource);
        default:
            return nullptr;
    }
}

/// Whether its file's renderer can draw
inline bool IsResourceReady(const RendererResource& resource) {
    const RendererData* pData = GetRendererData(resource);
    return pData != nullptr && (pData->flags & RendererData::Flag_Ready) != 0;
}

/// The draw pass in the resource's file
inline u32 GetResourceDrawPass(const RendererResource& resource) {
    if (const ParticleResource* pCommon = GetCommonResource(resource)) return static_cast<u32>(pCommon->drawPass);
    switch (GetRendererKind(resource)) {
        case RendererKind::RadialBlur:
        case RendererKind::Volume:
            return static_cast<u32>(*static_cast<const MeshResource&>(resource).pDrawPass);
        default:
            return 0;
    }
}

/// vfx_Renderer.cpp: the buffers of an emitter and its set
void BindEmitterC14Buffers(nn::gfx::CommandBuffer* pCmd, const RenderInfo& info, const VariationRecord& variation, s32 copy);

}  // namespace nn::vfx
