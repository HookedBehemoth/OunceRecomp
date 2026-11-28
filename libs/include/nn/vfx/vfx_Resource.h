#pragma once

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Shader.h"
#include "nn/gfx/gfx_State.h"
#include "nn/types.h"
#include "nn/vfx/vfx_EmitterBuffer.h"
#include "nn/vfx/vfx_Primitive.h"

namespace nn::vfx {

class Renderer;
struct RenderInfo;

struct VertexBufferBind {
    u8 reserved00[2] = {};
    s16 location = -1;
    u16 buffer = 0;
    u8 reserved06[0x22] = {};
};
static_assert(sizeof(VertexBufferBind) == 0x28);
static_assert(NN_OFFSETOF(VertexBufferBind, location) == 0x02);
static_assert(NN_OFFSETOF(VertexBufferBind, buffer) == 0x04);

struct TextureListEntry {
    nn::gfx::DescriptorSlot sampler{~0ull};
    nn::gfx::DescriptorSlot texture{~0ull};
    u8 reserved10[0x30] = {};
};
static_assert(sizeof(TextureListEntry) == 0x40);
static_assert(NN_OFFSETOF(TextureListEntry, sampler) == 0x00);
static_assert(NN_OFFSETOF(TextureListEntry, texture) == 0x08);

struct VariationRecord {
    const nn::gfx::Shader* pShader = nullptr;
    nn::gfx::VertexState vertexState{};
    u8 reserved028[0x10] = {};
    const VertexBufferBind* pVertexBuffers = nullptr;
    s32 vertexBufferCount = 0;
    u8 reserved044[4] = {};
    u8 bindVertexBuffers = 0;
    u8 reserved049[0x68 - 0x49] = {};
    s8 viewSlots[2] = {-1, -1};
    s8 textureASlots[2] = {-1, -1};
    s8 textureBSlots[2] = {-1, -1};
    s8 textureCSlots[2] = {-1, -1};
    BufferSlots esetOwnerBlock{};
    BufferSlots esetBlock{};
    BufferSlots emitterOwnerBlock{};
    BufferSlots emitterBlock{};
    BufferSlots emitterBlock4f0{};
    BufferSlots emitterBlock288{};
    const s8* pTextureSlots = nullptr;
    u8 reserved0a8[0x10] = {};
    const TextureListEntry* pTextures = nullptr;
    s32 textureCount = 0;
    u8 reserved0c4[0x108 - 0xc4] = {};
};
static_assert(NN_OFFSETOF(VariationRecord, vertexState) == 0x08);
static_assert(NN_OFFSETOF(VariationRecord, pVertexBuffers) == 0x38);
static_assert(NN_OFFSETOF(VariationRecord, vertexBufferCount) == 0x40);
static_assert(NN_OFFSETOF(VariationRecord, bindVertexBuffers) == 0x48);
static_assert(NN_OFFSETOF(VariationRecord, viewSlots) == 0x68);
static_assert(NN_OFFSETOF(VariationRecord, esetOwnerBlock) == 0x70);
static_assert(NN_OFFSETOF(VariationRecord, emitterBlock288) == 0x98);
static_assert(NN_OFFSETOF(VariationRecord, pTextureSlots) == 0xa0);
static_assert(NN_OFFSETOF(VariationRecord, pTextures) == 0xb8);
static_assert(NN_OFFSETOF(VariationRecord, textureCount) == 0xc0);
static_assert(sizeof(VariationRecord) == 0x108);

class RendererResource {
public:
    virtual bool IsReady() const { return true; }
    virtual u32 GetResourceType() const { return 0; }
    virtual void Bind(nn::gfx::CommandBuffer*, Renderer*, RenderInfo&) {}

protected:
    ~RendererResource() = default;
};
static_assert(sizeof(RendererResource) == 0x08);

struct ParticleResource : public RendererResource {
    s8 variationIndex[0x38] = {};
    const VariationRecord* pVariations = nullptr;
    u8 reserved48[0x10] = {};
    const BufferSlots* pParticleBlocks = nullptr;
    u8 reserved60[0x10] = {};
    Primitive* pPrimitive = nullptr;
    u8 reserved78[8] = {};
    nn::gfx::BlendState blendState{};
    nn::gfx::DepthStencilState depthStencilState{};
    nn::gfx::RasterizerState rasterizerState{};
    u8 reservedF4[4] = {};
    u64 viewBlockAlignment = 0x100;

    void Bind(nn::gfx::CommandBuffer* pCmd, Renderer* pRenderer, RenderInfo& info) override;

protected:
    ~ParticleResource() = default;
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(ParticleResource, pVariations) == 0x40);
static_assert(NN_OFFSETOF(ParticleResource, pParticleBlocks) == 0x58);
static_assert(NN_OFFSETOF(ParticleResource, pPrimitive) == 0x70);
static_assert(NN_OFFSETOF(ParticleResource, blendState) == 0x80);
static_assert(NN_OFFSETOF(ParticleResource, depthStencilState) == 0xa8);
static_assert(NN_OFFSETOF(ParticleResource, rasterizerState) == 0xc4);
static_assert(NN_OFFSETOF(ParticleResource, viewBlockAlignment) == 0xf8);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(ParticleResource) == 0x100);

}  // namespace nn::vfx
