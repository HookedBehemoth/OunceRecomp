#include "gsys/gsys_OutlineDepth.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

void OutlineDepth::View::SetSize(s32 newWidth, s32 newHeight) {
    width = newWidth;
    height = newHeight;
    buffer.SetVirtualSize(static_cast<f32>(width), static_cast<f32>(height));
    buffer.SetPhysicalArea(static_cast<f32>(nn::util::Min(width, 0)), static_cast<f32>(nn::util::Min(height, 0)), static_cast<f32>(nn::util::Max(width, 0)),
                           static_cast<f32>(nn::util::Max(height, 0)));
}

void OutlineDepth::View::Begin(agl::DrawHolder& holder) {
    constexpr u32 kTargetFlags = 0x100;   // (meaning U)
    constexpr f32 kFar = 1.0f;
    agl::DynamicTextureDesc desc;
    desc.pName = "OutlineDepth";
    desc.format = agl::TextureFormat::D32_Float;
    desc.width = static_cast<u32>(width);
    desc.height = static_cast<u32>(height);
    agl::record::FreeTexture(pTexture);
    agl::DynamicTexture& made = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::OutlineDepth);
    pTexture = &made;
    target.Show(made, target.level, target.layer);
    buffer.SetRenderTargetDepth(&target);
    sampler.Show(made);

    agl::record::BeginTargets(buffer, holder, kTargetFlags);
    agl::record::SetViewport(agl::record::MakeViewport(buffer), holder, buffer);
    nn::gfx::CommandBuffer(holder.pCommands).ClearDepthStencil(kFar, 1, 0, 0);
}

void OutlineDepth::View::End(agl::DrawHolder& holder) {
    agl::record::PopTarget(holder);
    agl::record::Barrier(target.texture, holder, {nn::gfx::BarrierBit_OrderFragments});
}

}  // namespace gsys
