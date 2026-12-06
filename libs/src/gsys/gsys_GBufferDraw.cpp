#include "gsys/gsys_GBufferDraw.h"

#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "gsys/gsys_Env.h"

namespace gsys {

namespace {

using engine::TexturePlace;

constexpr s32 kChannel_Emission = 3;   // it is the scene's color

struct ChannelTexture {
    const char* pName;
    TexturePlace place;
    s32 viewSlot;   // of the view's textures
};
constexpr ChannelTexture kChannelTextures[RenderTargetFormat::ChannelCount] = {
    {"GBuffer(Albedo)", TexturePlace::GBufferDrawnAlbedo, 9},
    {"GBuffer(Normal)", TexturePlace::GBufferDrawnNormal, 10},
    {"GBuffer(MaterialID)", TexturePlace::GBufferDrawnMaterialId, 12},
    {"GBuffer(Emission)", TexturePlace::GBufferDrawnEmission, 11},
    {"GBuffer(Shadow)", TexturePlace::GBufferDrawnShadow, 13}};

agl::RenderTargetColor& GetTarget(RenderTargetChannel& channel) { return reinterpret_cast<agl::RenderTargetColor&>(channel.colorTarget); }
bool HasChannel(const GBufferSet& set, s32 channel) { return ((set.channelMask >> channel) & 1u) != 0; }

void SetBounds(agl::Viewport& viewport, f32 width, f32 height) {
    constexpr u32 kModeCount = 6;
    if (static_cast<u32>(viewport.bounds.mode) >= kModeCount) return;
    const agl::ViewportBounds bounds = agl::CalcViewportBounds(width, height, viewport.bounds.mode);
    viewport.bounds.x0 = bounds.x0;
    viewport.bounds.y0 = bounds.y0;
    viewport.bounds.x1 = bounds.x1;
    viewport.bounds.y1 = bounds.y1;
}

void SetSize(GBufferSet& set, const agl::RenderBuffer& target, f32 width, f32 height) {
    set.buffer.SetVirtualSize(target.GetVirtualWidth(), target.GetVirtualHeight());
    set.buffer.SetPhysicalArea(std::min(width, 0.0f), std::min(height, 0.0f), std::max(width, 0.0f), std::max(height, 0.0f));
    SetBounds(set.viewport, target.GetVirtualWidth(), target.GetVirtualHeight());
}

void MakeChannelTexture(GBufferTexture& texture, RenderTargetChannel& channel, s32 index, agl::DrawHolder& holder, u32 width, u32 height) {
    agl::DynamicTextureDesc desc;
    desc.pName = kChannelTextures[index].pName;
    desc.format = static_cast<agl::TextureFormat>(channel.value);
    desc.width = width;
    desc.height = height;
    agl::DynamicTexture& made = agl::record::AllocateTexture(holder, desc, kChannelTextures[index].place);
    texture.pTexture = &made;
    texture.sampler.Show(made);
    agl::record::SetTargetTexture(GetTarget(channel), made);
}

}  // namespace

bool BeginGBuffer(RenderTargetFormat& format, agl::DrawHolder& holder, agl::RenderBuffer& target) {
    const f32* pArea = target.GetPhysicalArea();
    const f32 width = pArea[2] - pArea[0];
    const f32 height = pArea[3] - pArea[1];
    GBufferSet& drawn = format.drawn;
    auto& depthTarget = reinterpret_cast<agl::RenderTargetDepth&>(format.depthTarget);
    auto& colorTarget = reinterpret_cast<agl::RenderTargetColor&>(format.colorTarget);
    drawn.buffer.SetRenderTargetDepth(&depthTarget);
    SetSize(drawn, target, width, height);
    SetSize(format.merged, target, width * 0.5f, height * 0.5f);

    agl::record::ShownTexture& color = agl::record::GetShown(*target.GetRenderTargetColor(0));
    agl::record::SetTargetTexture(depthTarget, agl::record::GetShown(*target.GetRenderTargetDepth()));
    agl::record::SetTargetTexture(colorTarget, color);
    if (((drawn.channelMask | format.merged.channelMask) & RenderTargetFormat::AllChannels) == 0) return false;

    agl::RenderBufferClearValues values;
    for (f32(&clear)[4] : values.colors) clear[3] = 1.0f;
    values.depth = 1.0f;
    u32 newTargets = 0;
    u32 clearedTargets = 0;
    for (s32 c = 0; c < RenderTargetFormat::ChannelCount; ++c) {
        if (!HasChannel(drawn, c)) continue;
        RenderTargetChannel& channel = format.channels[c];
        GBufferTexture& texture = drawn.textures[c];
        if (c == kChannel_Emission) {
            texture.sampler.Show(color);
            agl::record::SetTargetTexture(GetTarget(channel), color);
        } else if (texture.pTexture == nullptr) {
            MakeChannelTexture(texture, channel, c, holder, static_cast<u32>(static_cast<s32>(width)), static_cast<u32>(static_cast<s32>(height)));
            newTargets |= 1u << channel.slot;
        }
        drawn.buffer.SetRenderTargetColor(channel.slot, &GetTarget(channel));
        if ((channel.flags & RenderTargetChannel::Flag_Clear) != 0) {
            clearedTargets |= 1u << channel.slot;
            std::copy(std::begin(channel.clearColor), std::end(channel.clearColor), values.colors[channel.slot]);
        }
    }
    agl::record::SetViewport(holder, drawn.viewport, drawn.buffer);
    agl::record::SetUpTargets(holder, drawn.buffer, drawn.viewport, newTargets, clearedTargets, values);
    return true;
}

void BindGBuffer(RenderTargetFormat& format, agl::DrawHolder& holder) {
    agl::record::SetViewport(holder, format.drawn.viewport, format.drawn.buffer);
    agl::record::BeginTargets(holder, format.drawn.buffer, 0);
}

void SetGBufferTextures(const RenderTargetFormat& format, RmViewRecord& view) {
    for (s32 c = 0; c < RenderTargetFormat::ChannelCount; ++c) {
        const GBufferSet& set = HasChannel(format.drawn, c) ? format.drawn : format.merged;
        if (HasChannel(set, c)) view.SetTexture(kChannelTextures[c].viewSlot, &set.textures[c].sampler);
    }
}

}  // namespace gsys
