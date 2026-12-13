#include "ui2d/ui2d_LayerDraw.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "ui2d/ui2d_LayoutDrawer.h"

namespace ui2d {

namespace {

// The game's objects that its panes' constants functions call: where a capture's texture comes from, its format
struct CaptureAllocator {
    const void* pVirtuals = nullptr;
    agl::DrawHolder* pHolder = nullptr;
};
struct CaptureFormats {
    const void* pVirtuals = nullptr;
};

/// The viewport's rectangle in NVN's pixels: from the first row up
Rect CalcPixels(const agl::Viewport& viewport, const agl::RenderBuffer& buffer) {
    const agl::ViewportBounds& bounds = viewport.bounds;
    const f32 virtualWidth = buffer.GetVirtualWidth();
    const f32 virtualHeight = buffer.GetVirtualHeight();
    f32 left = bounds.x0;
    f32 top = bounds.y0;
    switch (bounds.mode) {
    case sead::DeviceRotation::kRot90:
        left = bounds.y0;
        top = (virtualHeight - (bounds.x1 + bounds.x0)) + bounds.x0;
        break;
    case sead::DeviceRotation::kRot270:
        left = (virtualWidth - (bounds.y1 + bounds.y0)) + bounds.y0;
        top = bounds.x0;
        break;
    case sead::DeviceRotation::kRot180:
        left = (virtualWidth - (bounds.x1 + bounds.x0)) + bounds.x0;
        top = (virtualHeight - (bounds.y1 + bounds.y0)) + bounds.y0;
        break;
    case sead::DeviceRotation::kFlipX: left = (virtualWidth - (bounds.x1 + bounds.x0)) + bounds.x0; break;
    case sead::DeviceRotation::kFlipY: top = (virtualHeight - (bounds.y1 + bounds.y0)) + bounds.y0; break;
    default: break;
    }
    const f32* pArea = buffer.GetPhysicalArea();   // (the least x and y, the largest)
    const f32 areaWidth = pArea[2] - pArea[0];
    const f32 areaHeight = pArea[3] - pArea[1];
    f32 width = bounds.x1 - bounds.x0;
    f32 height = bounds.y1 - bounds.y0;
    if (bounds.mode == sead::DeviceRotation::kRot90 || bounds.mode == sead::DeviceRotation::kRot270) {
        const f32 turned = width;
        width = height;
        height = turned;
    }
    Rect rect;
    rect.x = (areaWidth * left) / virtualWidth + pArea[0];
    rect.width = (width * areaWidth) / virtualWidth;
    rect.height = (height * areaHeight) / virtualHeight;
    rect.y = (areaHeight - rect.height) - (pArea[1] + (areaHeight * top) / virtualHeight);
    return rect;
}

}  // namespace

void LayoutLayerDrawer::Draw(const ItemDrawInfo& info, nn::gfx::CommandBuffer& commands) const {
    agl::RenderBuffer& buffer = *info.pTargets->pBuffer;
    agl::DrawHolder& holder = *info.pTargets->pHolder;

    Viewport viewport;
    viewport.rect = CalcPixels(*info.pTargets->pViewport, buffer);
    Scissor scissor;
    scissor.x = static_cast<s32>(viewport.rect.x);
    scissor.y = static_cast<s32>(viewport.rect.y);
    scissor.width = static_cast<s32>(viewport.rect.width);
    scissor.height = static_cast<s32>(viewport.rect.height);

    agl::RenderTargetColor& target = *buffer.GetRenderTargetColor(0);
    agl::record::UpdateTargetView(target);
    const NvnTextureObject* pNvnTexture = agl::GetRenderManager().GetTexture(target.GetTextureId()).pNvnTexture;
    ColorView colorView;
    colorView.pNvnTexture = pNvnTexture;
    colorView.pNvnTextureView = target.GetNvnTextureView();

    const CanvasSystem& system = *pCanvas->pSystem;
    DrawResources& resources = *system.pResources;
    const Layout& layout = *pLayout->pOwner->pLayout;

    Framebuffer framebuffer(commands, agl::record::GetShown(target), viewport, pCanvas->view);
    LayerTargetBinder binder(holder, buffer);
    CaptureAllocator allocator{engine::pCaptureAllocatorVirtuals, &holder};
    CaptureFormats formats{engine::pCaptureFormatsVirtuals};
    const LayoutDrawer::Setting setting{
        .commands = commands,
        .holder = holder,
        .buffer = buffer,
        .framebuffer = framebuffer,
        .resource = resources.graphics,
        .bufferIndex = static_cast<u32>(resources.constants.frame),
        .target = {pNvnTexture, scissor.width, scissor.height, {}},
        .constants = {
            .objects = {agl::GetGraphicsDevice().pGfxDevice, &allocator, &formats, &resources.constants.GetRing(), pLayout->pUnk18},
            .values = {system.values[0], system.values[1]},
        },
    };
    LayoutDrawer::Place place;
    place.pView = &pCanvas->view;
    place.pColorView = &colorView;
    place.pBinder = &binder;
    place.viewport = viewport;
    place.scissor = scissor;
    place.hasViewport = true;
    place.hasScissor = true;
    place.hasConstantsAtDraw = layout.HasConstantsAtDraw();
    LayoutDrawer(setting).Draw(layout, place);
}

}  // namespace ui2d
