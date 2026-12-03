#pragma once

#include <string_view>

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
#include "nn/gfx/gfx_StateInfo.h"
#include "nn/types.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_Primitive.h"
#include "nn/vfx/vfx_ValueSource.h"

namespace nn::vfx {

class Renderer;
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

struct TextureListEntry {
    nn::gfx::DescriptorSlot sampler{~0ull};
    nn::gfx::DescriptorSlot texture{~0ull};
    nn::gfx::SamplerInfo samplerInfo{};
    u8 reserved24[0xc] = {};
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
    u8 isFreeNeeded = 0;   // (?)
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

// A renderer in an effect file
struct RendererData {
    static constexpr u8 Flag_Ready = 1u << 1;

    u8 reserved00[0x10] = {};
    u64 typeId = 0;   // the renderer's class
    u8 reserved18[7] = {};
    u8 flags = 0;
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

class RendererResource : public ValueSource {
public:
    virtual std::string_view GetName() const { return {}; }   // the first part of its channels' names
    virtual EmitterOwner* GetOwner() const { return nullptr; }

protected:
    ~RendererResource() = default;
};
static_assert(sizeof(RendererResource) == 0x08);

struct ParticleResource : public RendererResource {
    static constexpr s32 MaxVariations = 8;

    s8 variationIndex[MaxVariations] = {};     // by the number in a variation's name
    ResourceArray<DrawModuleResource*> modules{};
    const RendererData* pData = nullptr;
    EmitterOwner* pOwner = nullptr;
    s32 drawPass = 0;
    s32 displaySurfaceType = 0;
    ResourceArray<VariationRecord> variations{};
    ResourceArray<VertexBufferSlot> particleBlocks{};
    Primitive* pPrimitive = nullptr;
    void* pBlendStateMemory = nullptr;
    nn::gfx::BlendState blendState{};
    nn::gfx::DepthStencilState depthStencilState{};
    nn::gfx::RasterizerState rasterizerState{};
    u8 reservedF4[4] = {};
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
    bool Init(const RendererData& data, const RendererResourceInitInfo& info);

protected:
    ~ParticleResource() = default;

private:
    void InitBase(const RendererData& data, const RendererResourceInitInfo& info);
    bool InitModules(const RendererData& data, const RendererResourceInitInfo& info);
    bool InitStates(const RendererResourceInitInfo& info);
    bool InitBlendState(const RendererResourceInitInfo& info);
    bool InitVariations(const RendererData& data, const RendererResourceInitInfo& info);
    bool InitTextures(VariationRecord& variation, const RendererData& data, const RendererResourceInitInfo& info);
    bool InitVertexInput(VariationRecord& variation, const RendererResourceInitInfo& info);
    bool ShareTextures(const RendererData& data, const RendererResourceInitInfo& info);
    void FindValues();
    u64 CalcChannelId(const RendererResourceInitInfo& info, std::string_view channel) const;
};
static_assert(NN_OFFSETOF(ParticleResource, drawPass) == 0x38);
static_assert(NN_OFFSETOF(ParticleResource, variations) == 0x40);
static_assert(NN_OFFSETOF(ParticleResource, particleBlocks) == 0x58);
static_assert(NN_OFFSETOF(ParticleResource, pPrimitive) == 0x70);
static_assert(NN_OFFSETOF(ParticleResource, blendState) == 0x80);
static_assert(NN_OFFSETOF(ParticleResource, depthStencilState) == 0xa8);
static_assert(NN_OFFSETOF(ParticleResource, rasterizerState) == 0xc4);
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
    u64 unk20 = 0;
};

// A module of a renderer
class DrawModuleResource {
public:
    virtual bool Init(const char* pName, const DrawModuleInitInfo& info) { return true; }   // false: no effect

protected:
    ~DrawModuleResource() = default;
};

/// The engine's, not ported: a file's shader (f_812723b0), texture (f_812723d0) and mesh (f_812723e0) by their keys, and
/// a slot in a shader (f_812bd080; < 0: none)
const nn::gfx::Shader* FindDrawShader(const EmitterOwner& owner, u64 key);
const TextureResource* FindTexture(const EmitterOwner& owner, u64 textureId);
Primitive* FindPrimitive(const EmitterOwner& owner, u64 meshId);
s8 FindShaderSlot(const nn::gfx::Shader* pShader, nn::gfx::ShaderStage stage, s32 kind, std::string_view name);

}  // namespace nn::vfx
