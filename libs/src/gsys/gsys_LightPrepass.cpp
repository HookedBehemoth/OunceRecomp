#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ScenePhaseParts.h"

namespace gsys {

namespace {

using scene::ReceiverWithMode;

/// A view's record of the light's direction, with its textures
struct PrepassRecord {
    u8 reserved000[0x1f0] = {};
    agl::TextureSamplerData sampler;              // +0x1f0
    void* pTexture = nullptr;                     // +0x2e8: a dynamic texture, as the others
    agl::RenderBuffer buffer;                     // +0x2f0
    agl::TargetData target;                       // +0x358
    agl::TextureSamplerData temporarySampler;     // +0x460
    void* pTemporary = nullptr;                   // +0x558
    agl::RenderBuffer temporaryBuffer;            // +0x560
    agl::TargetData temporaryTarget;              // +0x5c8
    agl::TextureSamplerData halfSamplers[2];      // +0x6d0
    void* pHalves[2] = {};                        // +0x8c0
    agl::RenderBuffer halfBuffers[2];             // +0x8d0
    agl::TargetData halfTargets[2];               // +0x9a0
    agl::RenderBuffer levelBuffer;                // +0xbb0: of the texture's second level
    agl::TargetData levelTarget;                  // +0xc18
    u8 reservedd20[0xe50 - 0xd20] = {};
    agl::TextureSamplerData shownSampler;         // +0xe50: with its channels in another order
    u8 isDrawn = 0;                               // +0xf48
    u8 isFreed = 0;                               // +0xf49
    u8 reservedf4a[2] = {};
    u32 options = 0;                              // +0xf4c: what the textures were made with
    const void* pUnkf50 = nullptr;                // +0xf50
    u8 reservedf58[0xfc0 - 0xf58] = {};
    f32 scale = 0.0f;                             // +0xfc0: of the size
};
static_assert(NN_OFFSETOF(PrepassRecord, pTexture) == NN_OFFSETOF(LightDirectionRecord, pTexture));
static_assert(NN_OFFSETOF(PrepassRecord, target) == 0x358);
static_assert(NN_OFFSETOF(PrepassRecord, pTemporary) == 0x558);
static_assert(NN_OFFSETOF(PrepassRecord, halfBuffers) == 0x8d0);
static_assert(NN_OFFSETOF(PrepassRecord, levelTarget) == 0xc18);
static_assert(NN_OFFSETOF(PrepassRecord, shownSampler) == 0xe50);
static_assert(NN_OFFSETOF(PrepassRecord, isDrawn) == NN_OFFSETOF(LightDirectionRecord, isDrawn));
static_assert(NN_OFFSETOF(PrepassRecord, scale) == 0xfc0);

constexpr u32 kFormat_TwoChannels = 10;
constexpr u32 kFormat_MoreChannels = 0x1e;
constexpr u8 kSwizzle_One = 1;
constexpr u8 kSwizzle_Red = 2;

bool HasMoreChannels(const ReceiverWithMode& receiver) {
    return ((receiver.hasUnk308 | receiver.hasUnk348 | receiver.hasUnk448 | receiver.hasUnk568) & 1) != 0;
}

u32 GetOptions(const ReceiverWithMode& receiver, const PrepassRecord& record) {
    u32 options = receiver.depthKind == 1 ? 2u : receiver.depthKind == 0 ? 1u : 0u;
    if (record.pUnkf50 != nullptr && (receiver.reserved1D0[0] & 1) != 0) options |= 8;
    if (receiver.hasTemporary != 0) options |= 0x10;
    return options | static_cast<u32>(receiver.hasHalf) << 5;
}

void SetSize(agl::RenderBuffer& buffer, u32 width, u32 height) {
    const auto widthF = static_cast<f32>(width);
    const auto heightF = static_cast<f32>(height);
    buffer.SetVirtualSize(widthF, heightF);
    buffer.SetPhysicalArea(0.0f, 0.0f, widthF, heightF);
}

/// The target shows the texture and is the buffer's first
void SetTarget(agl::RenderBuffer& buffer, agl::TargetData& target, const agl::DynamicTexture& texture, u32 level, u32 layer) {
    target.Show(texture, level, layer);
    buffer.SetRenderTargetColor(0, &reinterpret_cast<agl::RenderTargetColor&>(target));
}

agl::DynamicTextureDesc MakeDesc(const ReceiverWithMode& receiver, const char* pName, u32 width, u32 height) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = HasMoreChannels(receiver) ? kFormat_MoreChannels : kFormat_TwoChannels;
    desc.width = width;
    desc.height = height;
    return desc;
}

/// Replaces a texture of the frame, its sampler and its target
void Replace(agl::DrawHolder& holder, const agl::DynamicTextureDesc& desc, engine::TexturePlace place, void*& pTexture,
             agl::TextureSamplerData& sampler, agl::RenderBuffer& buffer, agl::TargetData& target) {
    SetSize(buffer, desc.width, desc.height);
    agl::record::FreeTexture(pTexture);
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, place);
    pTexture = &texture;
    sampler.Show(texture);
    SetTarget(buffer, target, texture, target.level, target.layer);
}

/// (pass_shadow_prepass)
void AllocateMain(const ReceiverWithMode& receiver, PrepassRecord& record, agl::DrawHolder& holder, u32 width, u32 height) {
    constexpr u32 kTextureOption = 6;
    constexpr u8 kSwizzle_Green = 3, kSwizzle_Blue = 4, kSwizzle_Alpha = 5;
    if (record.pTexture != nullptr) {
        agl::record::FreeTexture(record.pTexture);
        record.isFreed = 1;
    }
    record.isDrawn = 1;
    SetSize(record.buffer, width, height);
    agl::DynamicTextureDesc desc = MakeDesc(receiver, "shadow_prepass_light_buffer", width, height);
    desc.mipLevels = receiver.hasHalf != 0 ? 2 : 1;
    desc.unk30 = kTextureOption;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::LightPrepass);
    record.pTexture = &texture;
    record.sampler.Show(texture);
    record.shownSampler.Show(texture);
    SetTarget(record.buffer, record.target, texture, record.target.level, record.target.layer);
    const bool hasMore = HasMoreChannels(receiver);
    u8 (&swizzle)[4] = record.shownSampler.viewSwizzle;
    swizzle[0] = kSwizzle_Green;
    swizzle[1] = hasMore ? kSwizzle_Alpha : kSwizzle_One;
    swizzle[2] = hasMore ? kSwizzle_Blue : kSwizzle_One;
    swizzle[3] = kSwizzle_Red;
    record.shownSampler.flags |= agl::TextureSamplerData::Flag_Swizzle;
    record.shownSampler.dirty |= agl::TextureSamplerData::Dirty_Texture;
}

/// (pass_shadow_prepass_temp)
void AllocateTemporary(const ReceiverWithMode& receiver, PrepassRecord& record, agl::DrawHolder& holder, u32 width, u32 height) {
    if (receiver.hasTemporary != 0) {
        Replace(holder, MakeDesc(receiver, "shadow_prepass_light_buffer_temp", width, height), engine::TexturePlace::LightPrepassTemporary,
                record.pTemporary, record.temporarySampler, record.temporaryBuffer, record.temporaryTarget);
    }
    if (receiver.hasHalf != 1) return;
    const u32 shift = receiver.isHalfReduced != 0 ? 2 : 1;
    const agl::DynamicTextureDesc desc = MakeDesc(receiver, "shadow_prepass_light_buffer_temp_half", width >> shift, height >> shift);
    constexpr engine::TexturePlace kPlaces[2] = {engine::TexturePlace::LightPrepassHalfA, engine::TexturePlace::LightPrepassHalfB};
    for (s32 i = 0; i < 2; ++i) {
        Replace(holder, desc, kPlaces[i], record.pHalves[i], record.halfSamplers[i], record.halfBuffers[i], record.halfTargets[i]);
    }
    SetTarget(record.levelBuffer, record.levelTarget, *static_cast<const agl::DynamicTexture*>(record.pTexture), 1, 0);
    SetSize(record.levelBuffer, width >> 1, height >> 1);
}

}  // namespace

agl::RenderBuffer* scene::ReceiverWithMode::AllocateTextures(agl::DrawHolder& holder, u32 viewSlot, u32 width, u32 height) {
    if (flags != 1) return nullptr;
    auto& record = reinterpret_cast<PrepassRecord&>(pRecords[viewSlot < recordCount ? viewSlot : 0]);
    const u32 options = GetOptions(*this, record);
    if (record.options != options) {
        record.options = options;
        record.isDrawn = 0;
    }
    const auto scaledWidth = static_cast<u32>(record.scale * static_cast<f32>(width));
    const auto scaledHeight = static_cast<u32>(record.scale * static_cast<f32>(height));
    if (record.isDrawn == 0) AllocateMain(*this, record, holder, scaledWidth, scaledHeight);
    AllocateTemporary(*this, record, holder, scaledWidth, scaledHeight);
    return &record.buffer;
}

}  // namespace gsys
