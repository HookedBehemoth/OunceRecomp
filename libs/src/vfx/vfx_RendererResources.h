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
    return static_cast<const ShaderResourceBase&>(resource).pData;
}

/// Whether the renderer is marked with this name hash (the resource's vtable +0x2e8, through the renderer's +0x2f8)
inline bool HasRendererTag(const RendererResource& resource, u64 hash) {
    const RendererData* pData = GetRendererData(resource);
    const u64 size = static_cast<u64>(pData->tagCount) * pData->tagSize;
    for (u64 offset = 0; offset < size; offset += sizeof(u64)) {
        if (pData->pTags[offset / sizeof(u64)] == hash) return true;
    }
    return false;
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

/// The stripes' resources (vfx_StripeResource.cpp). The base and the variations are ParticleResource's; there is no
/// vertex input and no particle block. The stripes connected through the particles (f_812964a0)
class StripeAResource final : public ShaderResourceBase {
public:
    ResourceArray<s8> vertexSlots{};      // +0x58 "NnVfx3StripeAnchorPoint" in the vertex shader, by the variation
    ResourceArray<s8> drawBlockSlots{};   // +0x70 "NnVfx3StripeInfo"
    RenderStates states{};                // +0x88
    u64 viewBlockAlignment = 0;           // +0x108
    u8 isReady = 0;                       // +0x110
    u8 reserved111[7] = {};
    AlignedSize rendererSize{};           // +0x118: a renderer's memory
    AlignedSize gpuMemorySize{};          // +0x128: an emitter's
    const s32* pCalculationType = nullptr;     // +0x138
    const s32* pOptionType = nullptr;
    const s32* pTexturingType = nullptr;
    const s32* pDivisionCount = nullptr;       // +0x150
    const s32* pConnectionType = nullptr;
    const s32* pStripeLength = nullptr;
    const u8* pIsPerfectlyFollowEmitterEnabled = nullptr;   // +0x168
    const f32* pStartingPointAlpha = nullptr;
    const f32* pEndPointAlpha = nullptr;       // +0x178
    u8 reserved180[8] = {};
    const nn::util::Float3* pScale = nullptr;            // +0x188
    const nn::util::Float3* pScaleRandomness = nullptr;

    using RendererResource::Init;
    bool Init(const char* pName, RendererResourceInitInfo& info) override;   // f_812964a0
    void Finalize(const RendererFinalizeInfo& info) override;               // f_81297a40
    AlignedSize GetRendererSize() override { return rendererSize; }         // f_81297fa0
    AlignedSize GetGpuMemorySize() override { return gpuMemorySize; }       // f_81297fb0
    Renderer* CreateRenderer(RendererCreateInfo& info) override;            // f_81297fd0 (vfx_StripeRenderer.cpp)
    void Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) const override;   // f_81297ea0
    void RegisterTextureViews() override { RegisterVariationTextureViews(); }   // f_812982a0
    void RegisterSamplers(engine::GuestCode pRegister, u64 userData) override {      // f_812983a0
        RegisterVariationSamplers(pRegister, userData);
    }

private:
    bool FindValues();   // f_81297730
};
static_assert(NN_OFFSETOF(StripeAResource, vertexSlots) == 0x58);
static_assert(NN_OFFSETOF(StripeAResource, drawBlockSlots) == 0x70);
static_assert(NN_OFFSETOF(StripeAResource, states) == 0x88);
static_assert(NN_OFFSETOF(StripeAResource, viewBlockAlignment) == 0x108);
static_assert(NN_OFFSETOF(StripeAResource, isReady) == 0x110);
static_assert(NN_OFFSETOF(StripeAResource, gpuMemorySize) == 0x128);
static_assert(NN_OFFSETOF(StripeAResource, pCalculationType) == 0x138);
static_assert(NN_OFFSETOF(StripeAResource, pIsPerfectlyFollowEmitterEnabled) == 0x168);
static_assert(NN_OFFSETOF(StripeAResource, pScale) == 0x188);

/// The stripes through a particle's history: what B (f_8129ea80) and C (f_812a47a0) have alike
struct StripeBResource : public ShaderResourceBase {
    ResourceArray<s8> stripeSlots{};      // +0x58 "NnVfx3StripeAnchorPoint" in the vertex shader, by the variation
    RenderStates states{};                // +0x70
    u64 viewBlockAlignment = 0;           // +0xf0
    u8 isReady = 0;                       // +0xf8
    u8 reservedF9[7] = {};
    AlignedSize rendererSize{};           // +0x100
    AlignedSize gpuMemorySize{};          // +0x110: an emitter's
    const s32* pCalculationType = nullptr;     // +0x120
    const s32* pOptionType = nullptr;
    const s32* pDivisionCount = nullptr;       // +0x130
    const s32* pStripeLength = nullptr;
    const u8* pIsPerfectlyFollowEmitterEnabled = nullptr;   // +0x140

    AlignedSize GetRendererSize() override { return rendererSize; }         // f_812a0460, f_812a6020
    void Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) const override;   // f_812a0360, f_812a5f20
    AlignedSize GetGpuMemorySize() override { return gpuMemorySize; }       // f_812a0470, f_812a6030
    void Finalize(const RendererFinalizeInfo& info) override;               // f_8129ff20, f_812a5ae0
    void RegisterTextureViews() override { RegisterVariationTextureViews(); }   // f_812a0720, f_812a62c0
    void RegisterSamplers(engine::GuestCode pRegister, u64 userData) override {      // f_812a0820, f_812a63c0
        RegisterVariationSamplers(pRegister, userData);
    }

protected:
    ~StripeBResource() = default;

    // What both set up, then the sizes: pointSize per point of a stripe, rendererBaseSize before the stripes;
    // shortenToLifespan: a stripe holds no more points than a particle lives frames (C)
    bool InitStripe(const RendererData& data, const RendererResourceInitInfo& info, bool (StripeBResource::*findValues)(),
                    u64 rendererBaseSize, u64 pointSize, bool shortenToLifespan);
};
static_assert(NN_OFFSETOF(StripeBResource, stripeSlots) == 0x58);
static_assert(NN_OFFSETOF(StripeBResource, states) == 0x70);
static_assert(NN_OFFSETOF(StripeBResource, viewBlockAlignment) == 0xf0);
static_assert(NN_OFFSETOF(StripeBResource, isReady) == 0xf8);
static_assert(NN_OFFSETOF(StripeBResource, gpuMemorySize) == 0x110);
static_assert(NN_OFFSETOF(StripeBResource, pIsPerfectlyFollowEmitterEnabled) == 0x140);

/// HistoricalStripe2 (f_8129ea80)
class StripeB2Resource final : public StripeBResource {
public:
    const f32* pInitialRateOfHistory = nullptr;   // +0x148
    const f32* pDirectionChangeRatio = nullptr;
    const f32* pHistoryAirResistance = nullptr;   // +0x158
    u8 reserved160[8] = {};
    const nn::util::Float3* pScale = nullptr;     // +0x168
    const nn::util::Float3* pScaleRandomness = nullptr;
    const nn::util::Float3* pHistoryChangePeriod = nullptr;   // +0x178
    const nn::util::Float3* pHistoryAcceleration = nullptr;

    using RendererResource::Init;
    bool Init(const char* pName, RendererResourceInitInfo& info) override;   // f_8129ea80
    Renderer* CreateRenderer(RendererCreateInfo& info) override;            // f_812a0490 (vfx_StripeRenderer.cpp)

private:
    bool FindValues();   // f_8129fbc0
};
static_assert(NN_OFFSETOF(StripeB2Resource, pInitialRateOfHistory) == 0x148);
static_assert(NN_OFFSETOF(StripeB2Resource, pScale) == 0x168);
static_assert(NN_OFFSETOF(StripeB2Resource, pHistoryAcceleration) == 0x180);

/// HistoricalStripe1 (f_812a47a0)
class StripeCResource final : public StripeBResource {
public:
    u8 reserved148[0x10] = {};
    const nn::util::Float3* pScale = nullptr;     // +0x158
    const nn::util::Float3* pScaleRandomness = nullptr;

    using RendererResource::Init;
    bool Init(const char* pName, RendererResourceInitInfo& info) override;   // f_812a47a0
    Renderer* CreateRenderer(RendererCreateInfo& info) override;            // f_812a6050 (vfx_StripeRenderer.cpp)

private:
    bool FindValues();   // f_812a58e0
};
static_assert(NN_OFFSETOF(StripeCResource, pScale) == 0x158);

/// gsys' resources: the base's fields (as ShaderResourceBase's, without its draw pass and surface), the variations, one
/// mesh and the states
struct MeshResource : public RendererResource {
    s8 variationIndex[ParticleResource::MaxVariations] = {};
    ResourceArray<DrawModuleResource*> modules{};       // +0x10
    const RendererData* pData = nullptr;                // +0x28
    EmitterOwner* pOwner = nullptr;                     // +0x30
    ResourceArray<VariationRecord> variations{};        // +0x38
    ResourceArray<VertexBufferSlot> particleBlocks{};   // +0x50
    Primitive* pPrimitive = nullptr;                    // +0x68: the last variation's mesh
    RenderStates states{};                              // +0x70; its +0x7c (+0xec): 1 once set up
    const s32* pDrawPass = nullptr;                     // +0xf0

    /// gsys' radial blur and volume (f_802fd740, f_802fd370; gsys_VfxMeshRenderer.cpp)
    void Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) const override;

    bool IsSetUp() const { return states.reserved7c[0] != 0; }
    void SetSetUp(bool isSetUp) { states.reserved7c[0] = isSetUp ? 1 : 0; }

protected:
    ~MeshResource() = default;

    /// The radial blur's resource Init (f_80881980; the volume's f_808807d0 is the same): the base's modules, the
    /// states, each variation's shader, slots and the mesh's vertex input, then the draw pass (vfx_ParticleResource.cpp).
    /// False: a state's value is missing or there is no room
    bool InitMesh(const RendererData& data, const RendererResourceInitInfo& info);
    /// Its Finalize (f_82bec680): what InitMesh made goes back
    void FinalizeMesh(const RendererFinalizeInfo& info);
};
static_assert(NN_OFFSETOF(MeshResource, modules) == 0x10);
static_assert(NN_OFFSETOF(MeshResource, pData) == 0x28);
static_assert(NN_OFFSETOF(MeshResource, variations) == 0x38);
static_assert(NN_OFFSETOF(MeshResource, particleBlocks) == 0x50);
static_assert(NN_OFFSETOF(MeshResource, pPrimitive) == 0x68);
static_assert(NN_OFFSETOF(MeshResource, states) + NN_OFFSETOF(RenderStates, blendState) == 0x78);
static_assert(NN_OFFSETOF(MeshResource, states) + NN_OFFSETOF(RenderStates, depthStencilState) == 0xa0);
static_assert(NN_OFFSETOF(MeshResource, states) + NN_OFFSETOF(RenderStates, rasterizerState) == 0xbc);
static_assert(NN_OFFSETOF(MeshResource, pDrawPass) == 0xf0);

/// The particles' resource and the stripes' begin with the same fields, up to the variations
inline const ShaderResourceBase* GetCommonResource(const RendererResource& resource) {
    switch (GetRendererKind(resource)) {
        case RendererKind::Particle:
        case RendererKind::StripeA:
        case RendererKind::StripeB:
        case RendererKind::StripeC:
            return static_cast<const ShaderResourceBase*>(&resource);
        default:
            return nullptr;
    }
}

/// The draw pass in the resource's file
inline u32 GetResourceDrawPass(const RendererResource& resource) {
    if (const ShaderResourceBase* pCommon = GetCommonResource(resource)) return static_cast<u32>(pCommon->drawPass);
    switch (GetRendererKind(resource)) {
        case RendererKind::RadialBlur:
        case RendererKind::Volume:
            return static_cast<u32>(*static_cast<const MeshResource&>(resource).pDrawPass);
        default:
            return 0;
    }
}

/// vfx_renderer_program_bind (vfx_Renderer.cpp): the program, then the draw modules' and the callbacks' binds
void BindProgram(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, const nn::gfx::Shader* pProgram, RenderInfo& info);

/// vfx_Renderer.cpp: the buffers of an emitter and its set
void BindEmitterC14Buffers(nn::gfx::CommandBuffer* pCmd, const RenderInfo& info, const VariationRecord& variation, s32 copy);

}  // namespace nn::vfx
