#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ScenePhaseParts.h"

namespace gsys {

namespace {

using scene::ReceiverWithMode;

using PrepassRecord = ShadowPrepassRecord;

bool HasMoreChannels(const ReceiverWithMode& receiver) {
    return ((receiver.useStaticDepthShadow | receiver.useDecalAo | receiver.useDepth2Normal | receiver.usePreCombSsao) & 1) != 0;
}

u32 GetOptions(const ReceiverWithMode& receiver, const PrepassRecord& record) {
    const scene::ShadowPrepassResolution resolution = receiver.resolutionMode;
    u32 options = resolution == scene::ShadowPrepassResolution::Half ? 2u : resolution == scene::ShadowPrepassResolution::Full ? 1u : 0u;
    if (record.pSsOcclusion != nullptr && (receiver.prepassFlags & 1) != 0) options |= 8;
    if (receiver.screenSpaceBlurType != 0) options |= 0x10;
    return options | static_cast<u32>(receiver.useMipLevelBlur) << 5;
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
    buffer.SetRenderTargetColor(0, &target);
}

agl::DynamicTextureDesc MakeDesc(const ReceiverWithMode& receiver, const char* pName, u32 width, u32 height) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = HasMoreChannels(receiver) ? agl::TextureFormat::R8_G8_B8_A8_Unorm : agl::TextureFormat::R8_G8_Unorm;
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
    using agl::TextureSwizzle;
    const auto toByte = [](TextureSwizzle s) { return nn::util::ToUnderlying(s); };
    if (record.pTexture != nullptr) {
        agl::record::FreeTexture(record.pTexture);
        record.isFreed = 1;
    }
    record.isDrawn = 1;
    SetSize(record.buffer, width, height);
    agl::DynamicTextureDesc desc = MakeDesc(receiver, "shadow_prepass_light_buffer", width, height);
    desc.mipLevels = receiver.useMipLevelBlur != 0 ? 2 : 1;
    desc.flags = agl::DynamicTextureDescFlag::Image | agl::DynamicTextureDescFlag::Unk2;
    agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::LightPrepass);
    record.pTexture = &texture;
    record.sampler.Show(texture);
    record.shownSampler.Show(texture);
    SetTarget(record.buffer, record.target, texture, record.target.level, record.target.layer);
    const bool hasMore = HasMoreChannels(receiver);
    u8 (&swizzle)[4] = record.shownSampler.viewSwizzle;
    swizzle[0] = toByte(TextureSwizzle::Green);
    swizzle[1] = toByte(hasMore ? TextureSwizzle::Alpha : TextureSwizzle::One);
    swizzle[2] = toByte(hasMore ? TextureSwizzle::Blue : TextureSwizzle::One);
    swizzle[3] = toByte(TextureSwizzle::Red);
    record.shownSampler.flags |= agl::TextureSamplerData::Flag_Swizzle;
    record.shownSampler.dirty |= agl::TextureSamplerData::Dirty_Texture;
}

/// (pass_shadow_prepass_temp)
void AllocateTemporary(const ReceiverWithMode& receiver, PrepassRecord& record, agl::DrawHolder& holder, u32 width, u32 height) {
    if (receiver.screenSpaceBlurType != 0) {
        Replace(holder, MakeDesc(receiver, "shadow_prepass_light_buffer_temp", width, height), engine::TexturePlace::LightPrepassTemporary,
                record.pTemporary, record.temporarySampler, record.temporaryBuffer, record.temporaryTarget);
    }
    if (receiver.useMipLevelBlur != 1) return;
    const u32 shift = receiver.useMipLevelBlurReduce != 0 ? 2 : 1;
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
