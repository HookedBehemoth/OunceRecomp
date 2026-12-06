// The static depth shadow: its depth texture as the target that its pass draws to, and the VSM/ESM conversion and blur.
#include <algorithm>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_TextureLevels.h"
#include "agl/agl_UniformRing.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"

namespace gsys {

namespace {

enum class VsmFormat : u8 {
    R8 = 0x05,
    R16F = 0x09,
    R32F = 0x14,
    Rg8 = 0x15,
    Rg16F = 0x19,
    Rg32F = 0x27,
};

/// Uniform block for converting the static shadow depth texture to VSM or ESM (0x20 bytes).
struct StaticShadowConvertBlock {
    u32 width = 0;
    u32 height = 0;
    f32 invWidth = 0.0f;
    f32 invHeight = 0.0f;
    f32 nearZ = 0.0f;
    f32 farZ = 1.0f;
    f32 exponent = 0.0f;
    f32 pad = 0.0f;
};
static_assert(sizeof(StaticShadowConvertBlock) == 0x20);

/// Sets up a plain color-write draw state for a full-screen blur pass.
void ApplyBlurState(agl::DrawHolder& holder, u32 colorMask) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    state.colorMask = (state.colorMask & ~0xfu) | colorMask;
    agl::record::Apply(holder, state);
}

/// Applies uniform component swizzle to a sampler and marks it for re-registration.
void SetUniformSwizzle(agl::TextureSamplerData& sampler, u8 channel) {
    for (u8& component : sampler.viewSwizzle) component = channel;
    sampler.flags |= agl::TextureSamplerData::Flag_Swizzle;
    sampler.dirty |= agl::TextureSamplerData::Dirty_Texture;
}

/// Records one directional blur pass into `targetBuffer` using `source`.
void DrawBlurPass(agl::DrawHolder& holder, const agl::RenderBuffer& targetBuffer, const agl::Viewport& viewport,
                  agl::TextureSamplerData& source, s32 blurKind, bool isFirst) {
    constexpr s32 kProgram_Blur = 16;
    constexpr s32 kUnkBit = 1;
    constexpr f32 kOne[2] = {1.0f, 1.0f};
    constexpr f32 kZero[2] = {};
    const s32 variation = (isFirst ? 2 : 0) | (blurKind << 2) | kUnkBit;
    const agl::ShaderProgram& program =
        *agl::record::GetSystemProgram(kProgram_Blur).pVariations->GetVariation(static_cast<u32>(std::max(variation, 0)));
    agl::record::BindProgram(holder, program);
    agl::record::TextureDraw draw;
    draw.pSampler = &source;
    draw.pViewport = &viewport;
    draw.pScale = kOne;
    draw.pPosition = kZero;
    agl::record::DrawTexture(holder, program, draw);
    (void)targetBuffer;
}

/// Maps a two-channel VSM blur format to the corresponding single-channel temporary format.
u8 MapVsmTempFormat(u32 format) {
    switch (static_cast<VsmFormat>(format)) {
    case VsmFormat::Rg8: return static_cast<u8>(VsmFormat::R8);
    case VsmFormat::Rg16F: return static_cast<u8>(VsmFormat::R16F);
    case VsmFormat::Rg32F: return static_cast<u8>(VsmFormat::R32F);
    default: return static_cast<u8>(format);
    }
}

}  // namespace

void StaticShadowDraw::SetUpTexture(u8 format, u32 size, u32 mipLevels, u8 shapeFlags) {
    texture.format = format;
    texture.SetUpShape(agl::DynamicTextureShape::Type_2d, size, size, 1, mipLevels, shapeFlags, 0);
    texture.memory = memory;
    texture.Reregister(nullptr, false);
    sampler.Show(texture);
}

void StaticShadowDraw::Begin(agl::DrawHolder& holder, u8 format, u32 size) {
    constexpr u32 kDepth = 1u << 8;
    if (mode == Mode::OwnMemory) {
        SetUpTexture(format, size, 1, 0);
        depthTarget.Show(texture, depthTarget.level, depthTarget.layer);
    } else {
        agl::DynamicTextureDesc desc;
        desc.pName = "static_shadow_depth";
        desc.format = format;
        desc.width = size;
        desc.height = size;
        agl::record::FreeTexture(pTexture);
        agl::DynamicTexture& allocated = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::StaticShadow);
        pTexture = &allocated;
        depthTarget.Show(agl::record::GetShown(allocated), depthTarget.level, depthTarget.layer);
    }

    const f32 side = static_cast<f32>(size);
    buffer.SetRenderTargetDepth(&reinterpret_cast<agl::RenderTargetDepth&>(depthTarget));
    buffer.SetVirtualSize(side, side);
    buffer.SetPhysicalArea(0.0f, 0.0f, side, side);
    const agl::Viewport viewport = agl::record::MakeViewport(side, side);

    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) {
        color[0] = color[1] = color[2] = 0.0f;
        color[3] = 1.0f;
    }
    values.depth = 1.0f;
    agl::record::SetUpTargets(holder, buffer, viewport, kDepth, kDepth, values);
    agl::record::SetViewport(holder, viewport, buffer);
}

void StaticShadowDraw::ConvertDepth(agl::DrawHolder& holder, const SunShadowModule& module, Mode modeIndex) {
    constexpr s32 kProgram_DepthConvert = 112;
    constexpr u8 kShapeFlag_Image = 0x20;
    const u32 mipLevels = modeIndex == Mode::Exponential ? module.staticShadowMipCount : 1u;
    SetUpTexture(static_cast<u8>(module.staticShadowBlurFormat), module.staticShadowBlurSize, mipLevels, kShapeFlag_Image);
    blurTargetB.Show(texture, blurTargetB.level, blurTargetB.layer);

    const f32 side = static_cast<f32>(texture.GetWidth());
    blurBufferB.SetVirtualSize(side, side);
    blurBufferB.SetPhysicalArea(0.0f, 0.0f, side, side);

    const agl::ShaderProgramVariations& variations = *agl::record::GetSystemProgram(kProgram_DepthConvert).pVariations;
    const agl::ShaderProgram& program = *variations.GetVariation(static_cast<u32>(modeIndex) * variations.pOptions[0].stride);
    agl::record::BindProgram(holder, program);

    agl::record::Sampler sourceSampler(false);
    sourceSampler.Set(pTexture);
    agl::record::Image outputImage(texture, 0, 0);

    const auto& sourceData = reinterpret_cast<const agl::TextureSamplerData&>(sourceSampler.Get());
    const u32 width = sourceData.GetWidth();
    const u32 height = sourceData.GetHeight();
    StaticShadowConvertBlock uniforms;
    uniforms.width = width;
    uniforms.height = height;
    uniforms.invWidth = 1.0f / static_cast<f32>(width);
    uniforms.invHeight = 1.0f / static_cast<f32>(height);
    if (modeIndex == Mode::Exponential) {
        uniforms.nearZ = projection.GetNear();
        uniforms.farZ = projection.GetFar();
        uniforms.exponent = module.unkE24;
    }

    const agl::UniformBlock& block = agl::GetUniformRing().Allocate(&uniforms, sizeof(uniforms));
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(0), 0);
    sourceSampler.Bind(holder, program, 0);
    agl::record::BindImage(holder, program, outputImage.Get());

    nn::gfx::CommandBuffer(holder.pCommands).Dispatch((width + 15) >> 4, (height + 15) >> 4, 1);
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture),
                         {nn::gfx::BarrierBit_OrderFragments});
}

void StaticShadowDraw::Blur(agl::DrawHolder& holder, s32 blurKind, s32 blurCount, SwizzleChannel swizzleChannel,
                            bool writesX, bool writesY) {
    const agl::Viewport viewport = agl::record::MakeViewport(blurBufferA);
    agl::record::SetViewport(holder, viewport, blurBufferA);
    if (blurCount < 1) return;

    const u32 finalMask = (writesY ? nn::gfx::ChannelMask_G : 0u) | (writesX ? nn::gfx::ChannelMask_R : 0u);
    for (s32 i = 0; i < blurCount; ++i) {
        ApplyBlurState(holder, nn::gfx::ChannelMask_R);
        agl::record::Sampler srcA(false);
        srcA.Set(&texture);
        auto& srcAData = reinterpret_cast<agl::TextureSamplerData&>(srcA.Get());
        SetUniformSwizzle(srcAData, static_cast<u8>(swizzleChannel));
        agl::record::BeginTargets(holder, blurBufferA, 1);
        DrawBlurPass(holder, blurBufferA, viewport, srcAData, blurKind, true);
        agl::record::PopTarget(holder);
        agl::record::Barrier(holder, *static_cast<const agl::record::BarrierTarget*>(pBlurTexture),
                             {nn::gfx::BarrierBit_OrderFragments});

        ApplyBlurState(holder, finalMask);
        agl::record::Sampler srcB(false);
        srcB.Set(pBlurTexture);
        auto& srcBData = reinterpret_cast<agl::TextureSamplerData&>(srcB.Get());
        SetUniformSwizzle(srcBData, static_cast<u8>(SwizzleChannel::Red));
        agl::record::BeginTargets(holder, blurBufferB, 1);
        DrawBlurPass(holder, blurBufferB, viewport, srcBData, blurKind, false);
        agl::record::PopTarget(holder);
        agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture),
                             {nn::gfx::BarrierBit_OrderFragments});
    }
}

void StaticShadowDraw::Filter(agl::DrawHolder& holder, const SunShadowModule& module, Mode mode) {
    ConvertDepth(holder, module, mode);
    agl::record::FreeTexture(pTexture);
    pTexture = nullptr;

    const bool isEsm = mode != Mode::Variance;
    agl::DynamicTextureDesc desc;
    desc.pName = isEsm ? "esm_blur_tmp" : "vsm_blur_tmp";
    desc.format = static_cast<u8>(isEsm ? module.staticShadowBlurFormat : MapVsmTempFormat(module.staticShadowBlurFormat));
    desc.width = module.staticShadowBlurSize;
    desc.height = module.staticShadowBlurSize;
    agl::record::FreeTexture(pBlurTexture);
    pBlurTexture = nullptr;
    agl::DynamicTexture& blurTemp = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::StaticShadow);
    pBlurTexture = &blurTemp;

    blurTargetA.Show(agl::record::GetShown(blurTemp), blurTargetA.level, blurTargetA.layer);
    const f32 side = static_cast<f32>(blurTemp.GetWidth());
    blurBufferA.SetVirtualSize(side, side);
    blurBufferA.SetPhysicalArea(0.0f, 0.0f, side, side);

    Blur(holder, module.staticShadowBlurKind, module.staticShadowBlurCount, SwizzleChannel::Red, true, false);
    if (!isEsm) {
        Blur(holder, module.staticShadowBlurKind, module.staticShadowBlurCount, SwizzleChannel::Green, false, true);
        if (texture.shape.levels >= 2) agl::record::MakeTextureLevels(holder, texture, 0);
    }

    agl::record::FreeTexture(pBlurTexture);
    pBlurTexture = nullptr;
}

void StaticShadowDraw::End(agl::DrawHolder& holder, SunShadowModule& module) {
    agl::record::PopTarget(holder);

    switch (mode) {
    case StaticShadowDraw::Mode::Variance:
    case StaticShadowDraw::Mode::Exponential:
        Filter(holder, module, mode);
        break;
    default:
        break;
    }
    module.staticShadowFlags = static_cast<u8>((module.staticShadowFlags & ~2u) | ((module.staticShadowFlags & 1u) << 1));
}

}  // namespace gsys
