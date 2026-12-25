#pragma once

#include "engine/engine_Boundary.h"
#include <string_view>

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
#include "nn/gfx/gfx_StateInfo.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_LinearAllocator.h"
#include "nn/vfx/vfx_ValueSource.h"

namespace nn::gfx {
class CommandBuffer;
}

namespace nn::vfx {

class Primitive;
class Renderer;
class DrawModule;
struct DrawModuleCreateInfo;
struct RendererCreateInfo;
struct RendererFinalizeInfo;
struct RenderInfo;
struct EmitterOwner;
struct InitContext;
struct SystemGpuInfo;
struct RendererResourceInitInfo;
struct TextureResource;
class DrawModuleResource;

// The slots of one name in the vertex and the pixel shader. < 0: none
struct SlotPair {
    s8 vertex = -1;
    s8 pixel = -1;
};
static_assert(sizeof(SlotPair) == 0x02);

/// A texture of a texture file: its view (+0x88) and the descriptor slot the system's register gives the view (+0x90,
/// Resource::RegisterTextureViews). The renderers' texture lists take the slot from there
inline const void* GetTextureView(const TextureResource& texture) {
    return *reinterpret_cast<const void* const*>(reinterpret_cast<const u8*>(&texture) + 0x88);
}
inline nn::gfx::DescriptorSlot& TextureSlotRef(TextureResource& texture) {
    return *reinterpret_cast<nn::gfx::DescriptorSlot*>(reinterpret_cast<u8*>(&texture) + 0x90);
}

struct TextureListEntry {
    nn::gfx::DescriptorSlot sampler{~0ull};
    nn::gfx::DescriptorSlot texture{~0ull};
    nn::gfx::SamplerInfo samplerInfo{};
    const TextureResource* pTexture = nullptr;
    u8 isFallback = 0;
    u8 reserved39[7] = {};
};
static_assert(NN_OFFSETOF(TextureListEntry, pTexture) == 0x30);
static_assert(sizeof(TextureListEntry) == 0x40);
static_assert(NN_OFFSETOF(TextureListEntry, sampler) == 0x00);
static_assert(NN_OFFSETOF(TextureListEntry, texture) == 0x08);

// A buffer of the vertex shader
struct VertexBufferSlot {
    s8 vertexSlot = -1;
    u8 pad01[3] = {};
    BufferKind kind = BufferKind_Uniform;
};
static_assert(sizeof(VertexBufferSlot) == 0x08);

// An array in a renderer's resource
template <typename T>
struct ResourceArray {
    T* pItems = nullptr;
    s32 count = 0;
    s32 capacity = 0;
    u8 isSetUp = 0;
    u8 isFreeNeeded = 0;   // 1: its allocator frees (ModuleList's is set so)
    u8 reserved12[6] = {};
};
static_assert(sizeof(ResourceArray<u8>) == 0x18);

// A renderer's data for one shader
struct VariationRecord {
    static constexpr s32 CustomTextureCount = 16;
    static constexpr s32 CustomBufferCount = 5;

    const nn::gfx::Shader* pShader = nullptr;
    nn::gfx::VertexState vertexState{};
    void* pVertexStateMemory = nullptr;
    u64 vertexStateMemorySize = 0;
    ResourceArray<nn::gfx::VertexAttributeStateInfo> vertexAttributes{};
    ResourceArray<nn::gfx::VertexBufferStateInfo> vertexBuffers{};
    s8 viewSlots[2] = {-1, -1};
    s8 frameBufferSlots[2] = {-1, -1};
    s8 depthBufferSlots[2] = {-1, -1};
    s8 curlNoiseSlots[2] = {-1, -1};
    BufferSlots esetOwnerBlock{};
    BufferSlots esetBlock{};
    BufferSlots emitterOwnerBlock{};
    BufferSlots emitterBlock{};
    BufferSlots emitterBlock4f0{};
    BufferSlots emitterBlock288{};
    ResourceArray<SlotPair> textureSlots{};
    ResourceArray<TextureListEntry> textures{};
    SlotPair customTextureSlots[CustomTextureCount]{};
    SlotPair customConstantBufferSlots[CustomBufferCount]{};
    SlotPair customStorageBufferSlots[CustomBufferCount]{};
    u8 reserved104[4] = {};
};
static_assert(NN_OFFSETOF(VariationRecord, vertexState) == 0x08);
static_assert(NN_OFFSETOF(VariationRecord, vertexAttributes) == 0x38);
static_assert(NN_OFFSETOF(VariationRecord, vertexBuffers) == 0x50);
static_assert(NN_OFFSETOF(VariationRecord, viewSlots) == 0x68);
static_assert(NN_OFFSETOF(VariationRecord, esetOwnerBlock) == 0x70);
static_assert(NN_OFFSETOF(VariationRecord, emitterBlock288) == 0x98);
static_assert(NN_OFFSETOF(VariationRecord, textureSlots) == 0xa0);
static_assert(NN_OFFSETOF(VariationRecord, textures) == 0xb8);
static_assert(NN_OFFSETOF(VariationRecord, customTextureSlots) == 0xd0);
static_assert(NN_OFFSETOF(VariationRecord, customStorageBufferSlots) == 0xfa);
static_assert(sizeof(VariationRecord) == 0x108);

// Names and values of one kind in an effect file. The hashes are the names' (CalcNameHash).
struct NameTable {
    const char* const* ppNames = nullptr;
    const u8* pValues = nullptr;
    const u64* pHashes = nullptr;
    s32 count = 0;
    s32 valueStride = 0;

    /// < 0: none
    s32 Find(std::string_view name) const;
    template <typename T>
    const T& GetValue(s32 index) const {
        return *reinterpret_cast<const T*>(pValues + static_cast<s64>(valueStride) * index);
    }
};
static_assert(sizeof(NameTable) == 0x20);

// A renderer's flags in an effect file
enum class RendererDataFlag : u8 {
    Ready = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(RendererDataFlag)

// A renderer in an effect file
struct RendererData {
    const u64* pTags = nullptr;   // name hashes the renderer is marked with (f_812551e0)
    u32 tagCount = 0;
    u32 tagSize = 0;              // 8
    u64 typeId = 0;   // the renderer's class
    u8 reserved18[7] = {};   // 33 bits, 24 bits: the order among the emitter's renderers
    RendererDataFlag flags{};
    const char* pTypeName = nullptr;   // +0x20: the renderer's class
    u8 reserved28[8] = {};
    NameTable variations{};   // "_0", "_1": the shaders' keys
    NameTable textures{};     // the samplers' names: the textures' numbers, as text
    NameTable meshes{};       // the meshes' numbers, as text
    ResourceList<const char*> modules{};
};
static_assert(NN_OFFSETOF(RendererData, typeId) == 0x10);
static_assert(NN_OFFSETOF(RendererData, flags) == 0x1f);
static_assert(NN_OFFSETOF(RendererData, pTypeName) == 0x20);
static_assert(NN_OFFSETOF(RendererData, modules) == 0x90);

/// What a renderer is made from: one object for its file record, its state and the renderers it makes (the engine's
/// RendererModuleResourceBase; the vtable offsets are its)
class RendererResource : public ValueSource {
public:
    virtual std::string_view GetName() const { return {}; }   // +0x2b8: the first part of its channels' names
    virtual EmitterOwner* GetOwner() const { return nullptr; }
    virtual Renderer* CreateRenderer(RendererCreateInfo&) { return nullptr; }   // +0x2d0
    virtual AlignedSize GetGpuMemorySize() { return {}; }
    virtual bool Init(const char* pName, RendererResourceInitInfo&) { return true; }   // +0x2a0; false: no effect
    virtual AlignedSize GetRendererSize() { return {}; }                                  // +0x290
    virtual s32 GetListEntryCount() { return 0; }
    virtual void Finalize(const RendererFinalizeInfo&) {}   // +0x2a8
    // Whether it draws nothing (+0x350: the particle renderer's isDisabled; the stripes' says false)
    virtual bool IsDisabled() const { return false; }
    // Its draw modules (+0x2d8, +0x2e0: null past the end)
    virtual s32 GetModuleCount() { return 0; }
    virtual DrawModuleResource* GetModule(s32) { return nullptr; }
    virtual bool HasVariation(s32) const { return false; }   // +0x2f0: the "_<n>" shader variation
    virtual s32 GetDrawPass() const { return 0; }             // +0x330
    // Whether a module or a variation reads the frame (+0x340) or the depth buffer (+0x348)
    virtual bool UsesFrameBuffer() const { return false; }
    virtual bool UsesDepthBuffer() const { return false; }
    /// Whether its file's renderer can draw (+0x320, f_81255190 in every resource: the base's below)
    virtual bool IsReady() const { return false; }
    /// Its program, states and buffers for a draw (+0x358; the base's f_81255280 binds nothing)
    virtual void Bind(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) const {}
    /// Its textures' descriptor slots, taken from the textures once the file is in the system (+0x300); the base's
    /// (f_81255080) passes it to its draw modules, which have none
    virtual void RegisterTextureViews() {}
    /// Its samplers' descriptor slots, each made by the system's register (+0x310): pRegister is game code, called as
    /// (DescriptorSlot* pOut, const SamplerInfo*, u64 userData); the base's (f_81254f80) passes it to its draw modules
    virtual void RegisterSamplers(engine::GuestCode pRegister, u64 userData) {}

    // Its values: "<its class>/<name>" among its owner's (vfx_RendererInit.cpp)
    FindResult FindFloat(const f32** ppOut, std::string_view name) override;
    FindResult FindFloat3(const nn::util::Float3** ppOut, std::string_view name) override;
    FindResult FindInt(const s32** ppOut, std::string_view name) override;
    FindResult FindBool(const u8** ppOut, std::string_view name) override;
    FindResult FindWritableFloat(f32** ppOut, std::string_view name) override;
    FindResult FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) override;
    FindResult FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) override;

protected:
    ~RendererResource() = default;
};
static_assert(sizeof(RendererResource) == 0x08);

// A renderer's states, from its values (the same block in every renderer resource)
struct RenderStates {
    void* pBlendStateMemory = nullptr;
    nn::gfx::BlendState blendState{};
    nn::gfx::DepthStencilState depthStencilState{};
    nn::gfx::RasterizerState rasterizerState{};
    u8 reserved7c[4] = {};
};
static_assert(NN_OFFSETOF(RenderStates, blendState) == 0x08);
static_assert(NN_OFFSETOF(RenderStates, depthStencilState) == 0x30);
static_assert(NN_OFFSETOF(RenderStates, rasterizerState) == 0x4c);
static_assert(sizeof(RenderStates) == 0x80);

/// What the resources of the renderers with shaders (particles, stripes) begin with, and what they set up alike
/// (vfx_ParticleResource.cpp)
struct ShaderResourceBase : public RendererResource {
    static constexpr s32 MaxVariations = 8;

    s8 variationIndex[MaxVariations] = {};     // by the number in a variation's name
    ResourceArray<DrawModuleResource*> modules{};
    const RendererData* pData = nullptr;
    EmitterOwner* pOwner = nullptr;
    s32 drawPass = 0;
    s32 displaySurfaceType = 0;
    ResourceArray<VariationRecord> variations{};

    std::string_view GetName() const override { return pData->pTypeName; }   // f_81254f10
    EmitterOwner* GetOwner() const override { return pOwner; }                // f_81254f60
    s32 GetModuleCount() override { return modules.count; }                   // f_81255230
    DrawModuleResource* GetModule(s32 index) override {                       // f_81255240
        return index >= 0 && index < modules.count ? modules.pItems[index] : nullptr;
    }
    bool HasVariation(s32 variation) const override { return variationIndex[variation] != -1; }   // f_82bea3e0
    s32 GetDrawPass() const override { return drawPass; }                     // f_81290e10
    bool UsesFrameBuffer() const override;                                    // f_81290b20
    bool UsesDepthBuffer() const override;                                    // f_81290c00
    bool IsReady() const override {                                           // f_81255190
        return pData != nullptr && nn::util::HasAny(pData->flags, RendererDataFlag::Ready);
    }

protected:
    ~ShaderResourceBase() = default;

    // vfx_renderer_res_base_init: the modules, the draw pass and the surface type
    void InitBase(const RendererData& data, const RendererResourceInitInfo& info);
    // The depth, blend and rasterizer states. false: a value is missing
    bool InitStates(RenderStates* pStates, const RendererResourceInitInfo& info);
    // f_8128f580: one record per variation
    bool InitVariationArray(const RendererData& data, const RendererResourceInitInfo& info);
    // A variation's shader and what every renderer finds in it: the buffers' slots, the textures and the view's block
    // (the alignment of which goes to *pViewBlockAlignment). No shader: true, with variation.pShader null
    bool InitVariation(s32 index, const RendererData& data, const RendererResourceInitInfo& info,
                       u64* pViewBlockAlignment);
    // Looks elsewhere for the textures that the file does not have, and gives the first variation's to the others
    bool ShareTextures(const RendererData& data, const RendererResourceInitInfo& info);
    // Every variation's texture list: each texture's descriptor slot from its texture (f_812570e0)
    void RegisterVariationTextureViews();
    // Every variation's texture list: each sampler's descriptor slot through the register (f_812572e0)
    void RegisterVariationSamplers(engine::GuestCode pRegister, u64 userData);
    // Of "emitter/renderer/channel"
    u64 CalcChannelId(const RendererResourceInitInfo& info, std::string_view channel) const;
    // Gives back the textures from elsewhere, the blend state's memory, the variations and the modules
    void FinalizeBase(RenderStates* pStates, const RendererFinalizeInfo& info);
    // f_8087fec0, the base renderer resource's Init: the variations' indexes, the data, the owner and the draw modules
    bool InitModules(const RendererData& data, const RendererResourceInitInfo& info);
    // f_8087fa20: the draw modules go back; the data and the owner are forgotten
    void FinalizeModules(const RendererFinalizeInfo& info);

private:
    bool InitBlendState(RenderStates* pStates, const RendererResourceInitInfo& info);
    bool InitTextures(VariationRecord& variation, const RendererData& data, const RendererResourceInitInfo& info);
};
static_assert(NN_OFFSETOF(ShaderResourceBase, pData) == 0x28);
static_assert(NN_OFFSETOF(ShaderResourceBase, drawPass) == 0x38);
static_assert(NN_OFFSETOF(ShaderResourceBase, variations) == 0x40);
static_assert(sizeof(ShaderResourceBase) == 0x58);

struct ParticleResource : public ShaderResourceBase {
    ResourceArray<VertexBufferSlot> particleBlocks{};
    Primitive* pPrimitive = nullptr;
    RenderStates states{};
    u64 viewBlockAlignment = 0x100;
    u8 isEnabledKnown = 0;
    u8 isDisabled = 0;
    u8 reserved102[6] = {};
    const s32* pShapeType = nullptr;
    const s32* pRepeatCount = nullptr;
    const s32* pSortType = nullptr;
    const u8* pIsEnabled = nullptr;
    u8 reserved128[0x10] = {};
    const nn::util::Float3* pInitialRotation = nullptr;
    const nn::util::Float3* pScale = nullptr;
    const nn::util::Float3* pScaleRandomness = nullptr;
    u8 reserved150[0x10] = {};
    u64 initialRotationId = 0;                 // of the particles' channel
    u64 scaleId = 0;

    /// vfx_ParticleResource.cpp. false: no effect
    using RendererResource::Init;
    bool Init(const RendererData& data, const RendererResourceInitInfo& info);

    bool IsDisabled() const override { return isDisabled != 0; }              // f_81290730
    void RegisterTextureViews() override { RegisterVariationTextureViews(); }   // f_81290740
    void RegisterSamplers(engine::GuestCode pRegister, u64 userData) override {      // f_81290840
        RegisterVariationSamplers(pRegister, userData);
    }
    /// vfx_particle_renderer_draw (vfx_Renderer.cpp): the variation's program, states, buffers and mesh
    GUEST_REPLACE(vfx_particle_renderer_draw) void Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) const override;

protected:
    ~ParticleResource() = default;

private:
    bool InitVariations(const RendererData& data, const RendererResourceInitInfo& info);
    bool InitVertexInput(VariationRecord& variation, const RendererResourceInitInfo& info);
    void FindValues();
};
static_assert(NN_OFFSETOF(ParticleResource, drawPass) == 0x38);
static_assert(NN_OFFSETOF(ParticleResource, variations) == 0x40);
static_assert(NN_OFFSETOF(ParticleResource, particleBlocks) == 0x58);
static_assert(NN_OFFSETOF(ParticleResource, pPrimitive) == 0x70);
static_assert(NN_OFFSETOF(ParticleResource, variations) == 0x40);
static_assert(NN_OFFSETOF(ParticleResource, particleBlocks) == 0x58);
static_assert(NN_OFFSETOF(ParticleResource, states) == 0x78);
static_assert(NN_OFFSETOF(ParticleResource, viewBlockAlignment) == 0xf8);
static_assert(NN_OFFSETOF(ParticleResource, pShapeType) == 0x108);
static_assert(NN_OFFSETOF(ParticleResource, pInitialRotation) == 0x138);
static_assert(sizeof(ParticleResource) == 0x170);

// What a renderer's module is set up with
struct DrawModuleInitInfo {
    InitContext* pContext = nullptr;
    SystemGpuInfo* pGpuInfo = nullptr;
    EmitterOwner* pOwner = nullptr;
    RendererResource* pRenderer = nullptr;
    u64 reserved20 = 0;
};

// What a renderer's module is given back with (f_8087fa20)
struct DrawModuleFinalizeInfo {
    InitContext* pContext = nullptr;
    RendererResource* pRenderer = nullptr;
    u64 userData = 0;
};

// A module of a renderer. Its record in the file begins as a renderer's (RendererData: its class at +0x20)
class DrawModuleResource {
public:
    // f_812597d0: its record and its renderer's resource. false: no effect
    virtual bool Init(const char* pName, const DrawModuleInitInfo& info) {
        m_pData = reinterpret_cast<const RendererData*>(pName);
        m_pRenderer = info.pRenderer;
        return true;
    }
    virtual DrawModule* CreateModule(DrawModuleCreateInfo&) { return nullptr; }   // +0x2b8
    std::string_view GetName() const { return m_pData->pTypeName; }              // f_81259800: its class
    virtual bool UsesFrameBuffer() const { return false; }                         // +0x2e0
    virtual bool UsesDepthBuffer() const { return false; }                         // +0x2e8
    virtual void Finalize(const DrawModuleFinalizeInfo&) {}                        // +0x298

protected:
    ~DrawModuleResource() = default;

    const RendererData* m_pData = nullptr;      // +0x08
    RendererResource* m_pRenderer = nullptr;    // +0x10
};

/// The owner's set's file's shader (f_8126a080), texture (f_8126a090) and mesh (f_80881400) by their keys, and a slot
/// in a shader (f_812bd080; < 0: none)
const nn::gfx::Shader* FindDrawShader(const EmitterOwner& owner, u64 key);
const TextureResource* FindTexture(const EmitterOwner& owner, u64 textureId);
Primitive* FindPrimitive(const EmitterOwner& owner, u64 meshId);
s8 FindShaderSlot(const nn::gfx::Shader* pShader, nn::gfx::ShaderStage stage, s32 kind, std::string_view name);

}  // namespace nn::vfx
