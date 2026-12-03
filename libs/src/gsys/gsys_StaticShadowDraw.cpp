// The static depth shadow: its depth texture as the target that its pass draws to.
#include "agl/agl_LocalTargets.h"
#include "gsys/gsys_SunShadow.h"

namespace gsys {

void StaticShadowDraw::Begin(agl::DrawHolder& holder, u8 format, u32 size) {
    constexpr u32 kDepth = 1u << 8;
    if (mode == Mode_OwnMemory) {
        texture.format = format;
        texture.SetUpShape(agl::DynamicTextureShape::Type_2d, size, size, 1, 1, 0, 0);
        texture.memory = memory;
        texture.Reregister(nullptr, false);
        reinterpret_cast<agl::TextureSamplerData&>(sampler).Show(texture);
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
    agl::Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + agl::kVirtualTableHeader;
    viewport.bounds = agl::CalcViewportBounds(side, side, *static_cast<const s32*>(engine::GetAddresses().pViewportMode));

    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) {
        color[0] = color[1] = color[2] = 0.0f;
        color[3] = 1.0f;
    }
    values.depth = 1.0f;
    agl::record::SetUpTargets(holder, buffer, viewport, kDepth, kDepth, values);
    agl::record::SetViewport(holder, viewport, buffer);
}

}  // namespace gsys
