#include "gsys/gsys_OutlineDepth.h"

#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

void OutlineDepth::View::SetSize(s32 newWidth, s32 newHeight) {
    width = newWidth;
    height = newHeight;
    buffer.SetVirtualSize(static_cast<f32>(width), static_cast<f32>(height));
    buffer.SetPhysicalArea(static_cast<f32>(std::min(width, 0)), static_cast<f32>(std::min(height, 0)), static_cast<f32>(std::max(width, 0)),
                           static_cast<f32>(std::max(height, 0)));
}

void OutlineDepth::View::Begin(agl::DrawHolder& holder) {
    constexpr u32 kFormat = 0x5c;
    constexpr u32 kTargetFlags = 0x100;   // (meaning U)
    constexpr f32 kFar = 1.0f;
    agl::DynamicTextureDesc desc;
    desc.pName = "OutlineDepth";
    desc.format = kFormat;
    desc.width = static_cast<u32>(width);
    desc.height = static_cast<u32>(height);
    agl::record::FreeTexture(pTexture);
    agl::DynamicTexture& made = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::OutlineDepth);
    pTexture = &made;
    target.Show(made, target.level, target.layer);
    buffer.SetRenderTargetDepth(&reinterpret_cast<agl::RenderTargetDepth&>(target));
    sampler.Show(made);

    agl::record::BeginTargets(holder, buffer, kTargetFlags);
    agl::record::SetViewport(holder, agl::record::MakeViewport(buffer), buffer);
    nn::gfx::CommandBuffer(holder.pCommands).ClearDepthStencil(kFar, 1, 0, 0);
}

void OutlineDepth::View::End(agl::DrawHolder& holder) {
    agl::record::PopTarget(holder);
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(target.texture), {nn::gfx::BarrierBit_OrderFragments});
}

}  // namespace gsys
