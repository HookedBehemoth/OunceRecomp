#include "nn/util/util_MinMax.h"
#include "ui2d/ui2d_DrawState.h"

#include "agl/agl_DrawHolder.h"
#include "agl/agl_LocalTargets.h"
#include "engine/engine_Calls.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_Math.h"

namespace ui2d {

namespace {

using TextureTarget = nn::gfx::NvnTextureTarget;

bool IsLayered2d(TextureTarget target) { return target == TextureTarget::Target2dArray || target == TextureTarget::Target2dMultisampleArray; }

struct NvnRegion {
    s32 x = 0;
    s32 y = 0;
    s32 z = 0;
    s32 width = 0;
    s32 height = 0;
    s32 depth = 0;
};

nn::gfx::CopyRegion ToNvnRegion(const CopyRegion& region, const NvnTextureObject* pNvnTexture) {
    nn::gfx::CopyRegion result{region.x, region.y, region.z, region.width, region.height, region.depth};
    const TextureTarget target = nn::gfx::Texture::GetTarget(pNvnTexture);
    const s32 layerCount = nn::util::Max(region.layerCount, 1);
    if (target == TextureTarget::Target1dArray) {
        result.yoffset = region.layer;
        result.height = layerCount;
    } else if (IsLayered2d(target)) {
        result.zoffset = region.layer;
        result.depth = layerCount;
    }
    return result;
}

NvnTextureViewObject MakeLevelView(u16 level) {
    NvnTextureViewObject view = {};
    nn::gfx::TextureView::SetDefaults(&view);
    nn::gfx::TextureView::SetLevels(&view, level, 1);
    return view;
}

/// A dynamic texture as a color target
struct TextureColorView {
    explicit TextureColorView(const agl::TextureData& texture) {
        nn::gfx::TextureView::SetDefaults(&nvnView);
        nn::gfx::TextureView::SetFormat(
            &nvnView, static_cast<nn::gfx::NvnFormat>(engine::pNvnFormats[static_cast<u8>(texture.format)]));
        nn::gfx::TextureView::SetTarget(&nvnView, TextureTarget::Target2d);
        nn::gfx::TextureView::SetLevels(&nvnView, 0, 1);
        nn::gfx::TextureView::SetLayers(&nvnView, 0, 1);
        view.pNvnTexture = agl::GetRenderManager().GetTexture(texture.textureId).pNvnTexture;
        view.pNvnTextureView = &nvnView;
    }
    TextureColorView(const TextureColorView&) = delete;

    NvnTextureViewObject nvnView = {};
    ColorView view;
};

void SetColorTarget(nn::gfx::CommandBuffer& gameCommands, const ColorView* pView) {
    nn::gfx::RenderingInfo info;
    info.colorAttachmentCount = 1;
    if (pView != nullptr) {
        info.colorAttachments[0].pTexture = pView->pNvnTexture;
        info.colorAttachments[0].pView = pView->pNvnTextureView;
    }
    nn::gfx::CommandBuffer::Wrap(gameCommands).BeginRendering(info);
    gameCommands.SetTargetsFlag(true);
}

}  // namespace

// ---- Rectangles and copies ------------------------------------------------------

bool Viewport::operator==(const Viewport& other) const {
    return rect.x == other.rect.x && rect.y == other.rect.y && rect.width == other.rect.width && rect.height == other.rect.height &&
           depthNear == other.depthNear && depthFar == other.depthFar;
}

bool Scissor::operator==(const Scissor& other) const {
    return x == other.x && y == other.y && width == other.width && height == other.height;
}

CopyRegion CopyRegion::FromRect(const Rect& rect) {
    const auto getStart = [](f32 start) { return start < 0.0f ? 0 : static_cast<s32>(nn::util::math::ceil(start - 0.5f)); };
    const auto getSize = [](f32 start, f32 size) {
        const f32 inside = start < 0.0f ? start + size : size;
        return static_cast<s32>(nn::util::math::ceil(nn::util::math::fmax(inside, 1.0f) - 0.5f));
    };
    CopyRegion region;
    region.x = getStart(rect.x);
    region.y = getStart(rect.y);
    region.width = getSize(rect.x, rect.width);
    region.height = getSize(rect.y, rect.height);
    return region;
}

void CopyTexture(NvnCommandBufferObject* pNvnCommands, const NvnTextureObject* pToTexture, const CopyRegion& to,
                 const NvnTextureObject* pFromTexture, const CopyRegion& from) {
    const nn::gfx::CopyRegion toRegion = ToNvnRegion(to, pToTexture);
    const nn::gfx::CopyRegion fromRegion = ToNvnRegion(from, pFromTexture);
    const NvnTextureViewObject toView = MakeLevelView(to.level);
    const NvnTextureViewObject fromView = MakeLevelView(from.level);
    nn::gfx::CommandBuffer(pNvnCommands).CopyTextureToTexture(pFromTexture, &fromView, &fromRegion, pToTexture, &toView, &toRegion, 0);
}

void ClearView(NvnCommandBufferObject* pNvnCommands, const ColorView& view, const f32 color[4]) {
    s32 level = 0;
    s32 layerCount = 0;
    bool hasLayers = false;
    TextureTarget target = TextureTarget::Target1d;
    if (view.pNvnTextureView == nullptr) {
        target = nn::gfx::Texture::GetTarget(view.pNvnTexture);
    } else {
        s32 levelCount = 0;
        s32 firstLayer = 0;
        nn::gfx::TextureView::GetLevels(view.pNvnTextureView, &level, &levelCount);
        nn::gfx::TextureView::GetTarget(view.pNvnTextureView, &target);
        hasLayers = nn::gfx::TextureView::GetLayers(view.pNvnTextureView, &firstLayer, &layerCount);
    }
    const auto ofLevel = [&](s32 size) { return nn::util::Max(size >> level, 1); };
    nn::gfx::CopyRegion region;
    region.width = nn::gfx::Texture::GetWidth(view.pNvnTexture);
    region.height = nn::gfx::Texture::GetHeight(view.pNvnTexture);
    region.depth = nn::gfx::Texture::GetDepth(view.pNvnTexture);
    region.width = ofLevel(region.width);
    if (target != TextureTarget::Target1d && target != TextureTarget::Target1dArray) region.height = ofLevel(region.height);
    if (target == TextureTarget::Target3d) region.depth = ofLevel(region.depth);
    if (hasLayers) {
        if (target == TextureTarget::Target1dArray) {
            region.height = layerCount;
        } else if (target == TextureTarget::Target3d || IsLayered2d(target)) {
            region.depth = layerCount;
        }
    }
    nn::gfx::CommandBuffer(pNvnCommands).ClearTexture(view.pNvnTexture, view.pNvnTextureView, &region, color, nn::gfx::ClearColorMask_Rgba);
}

Rect ProjectRect(const Rect& rect, const f32 (&matrix)[4][4], const Viewport& viewport, bool isYDown) {
    struct Point {
        f32 x;
        f32 y;
    };
    const auto project = [&](f32 x, f32 y) {
        const auto row = [&](s32 i) { return nn::util::math::fma(matrix[1][i], y, matrix[0][i] * x) + matrix[3][i]; };
        const f32 scale = 1.0f / row(3);
        return Point{row(0) * scale, row(1) * scale};
    };
    const Point first = project(rect.x, rect.y);
    const Point last = project(rect.x + rect.width, rect.y + rect.height);
    const auto toX = [&](f32 x) { return nn::util::math::fma((x + 1.0f) * 0.5f, viewport.rect.width, viewport.rect.x); };
    const auto toY = [&](f32 y) { return nn::util::math::fma((y + 1.0f) * 0.5f, viewport.rect.height, viewport.rect.y); };
    const f32 left = toX(first.x);
    const f32 right = toX(last.x);
    const f32 top = toY(isYDown ? first.y : -last.y);
    const f32 bottom = toY(isYDown ? last.y : -first.y);
    return {left, top, right - left, bottom - top};
}

// ---- The frame ------------------------------------------------------------------

void Framebuffer::SetTarget(const agl::TextureData& texture) {
    const TextureColorView view(texture);
    SetColorTarget(m_GameCommands, &view.view);
}

void Framebuffer::LeaveTarget() { m_GameCommands.SetTargetsFlag(false); }

void Framebuffer::ClearTexture(const agl::TextureData& texture, const f32 color[4]) {
    const TextureColorView view(texture);
    ClearView(m_GameCommands.GetNativeCommandBuffer(), view.view, color);
}

void Framebuffer::CopyTo(const agl::TextureData& texture, const Rect& paneRect) {
    const Rect rect = ProjectRect(paneRect, m_View.block.viewProjection, m_Viewport, false);
    const f32 targetWidth = static_cast<f32>(m_Target.GetWidth());
    const u32 targetRows = m_Target.GetHeight();
    const f32 targetHeight = static_cast<f32>(targetRows);
    const f32 right = rect.x + rect.width;
    const bool isInside = rect.x < targetWidth && right > 0.0f && rect.y < targetHeight && rect.width > 0.0f && rect.height > 0.0f &&
                          rect.y + rect.height > 0.0f;
    if (!isInside) return;

    // What of it the target has, and where that is in the texture. The target's first row is the bottom
    const f32 scaleX = static_cast<f32>(texture.GetWidth()) / rect.width;
    const f32 scaleY = static_cast<f32>(texture.GetHeight()) / rect.height;
    const f32 fromBottom = targetHeight - (rect.y + rect.height);
    const f32 left = rect.x < 0.0f ? 0.0f : rect.x;
    const f32 bottom = fromBottom < 0.0f ? 0.0f : fromBottom;
    const f32 width = (right > targetWidth ? targetWidth : right) - left;
    const f32 upper = rect.height + fromBottom;
    const f32 height = (upper > targetHeight ? targetHeight : upper) - bottom;
    const f32 cutLeft = nn::util::math::fmax(-rect.x, 0.0f);
    const f32 cutBottom = nn::util::math::fmax(scaleY * (fromBottom > -0.0f ? 0.0f : -fromBottom), 0.0f);

    CopyRegion from = CopyRegion::FromRect({left, bottom, width, height});
    const CopyRegion to = CopyRegion::FromRect({nn::util::math::fma(cutLeft, scaleX, 0.0f), cutBottom, scaleX * width, scaleY * height});
    const Rect& area = m_Viewport.rect;
    if (area.width != 0.0f || area.height != 0.0f) {
        const f32 areaScaleY = area.height / targetHeight;
        const s32 row = static_cast<s32>(targetRows) - (from.y + from.height);
        const s32 y = static_cast<s32>(nn::util::math::fma(areaScaleY, static_cast<f32>(row), area.y));
        if (y < 0) return;
        const f32 areaScaleX = area.width / targetWidth;
        from.x = static_cast<s32>(nn::util::math::fma(areaScaleX, static_cast<f32>(from.x), area.x));
        from.y = y;
        from.width = static_cast<s32>(areaScaleX * static_cast<f32>(from.width));
        from.height = static_cast<s32>(areaScaleY * static_cast<f32>(from.height));
    }
    agl::RenderManager& manager = agl::GetRenderManager();
    NvnCommandBufferObject* pCommands = m_GameCommands.GetNativeCommandBuffer();
    CopyTexture(pCommands, manager.GetTexture(texture.textureId).pNvnTexture, to, manager.GetTexture(m_Target.textureId).pNvnTexture, from);
    nn::gfx::CommandBuffer(pCommands).Barrier(nn::gfx::BarrierBit_InvalidateTexture);
}

// ---- Targets --------------------------------------------------------------------

LayerTargetBinder::LayerTargetBinder(agl::DrawHolder& holder, agl::RenderBuffer& buffer) {
    m_Begin.pHolder = &holder;
    m_Begin.pBuffer = &buffer;
    m_Begin.isBegun = 1;
}

void LayerTargetBinder::End() {
    if (m_Begin.isBegun != 1) return;
    agl::record::PopTarget(*m_Begin.pHolder);
    m_Begin.isBegun = 0;
}

void ViewTargetBinder::Begin() {
    if (m_IsBegun) return;
    SetColorTarget(*m_pGameCommands, m_pView);
    m_IsBegun = true;
}

void ViewTargetBinder::End() {
    if (!m_IsBegun) return;
    nn::gfx::CommandBuffer::Wrap(*m_pGameCommands).EndRendering();
    m_pGameCommands->SetTargetsFlag(false);
    m_IsBegun = false;
}

void TextureTargetBinder::Start(Framebuffer& framebuffer, const agl::TextureData& texture) {
    m_pFramebuffer = &framebuffer;
    framebuffer.SetTarget(texture);
    m_IsBegun = true;
}

// (the target stays set in NVN after End: it is not set again)
void TextureTargetBinder::Begin() { m_IsBegun = true; }

void TextureTargetBinder::End() {
    if (!m_IsBegun) return;
    m_pFramebuffer->LeaveTarget();
    m_IsBegun = false;
}

// ---- The bound state ------------------------------------------------------------

DrawState::DrawState(nn::gfx::CommandBuffer& gameCommands) : m_GameCommands(gameCommands), m_Commands(gameCommands), m_ViewTarget(&gameCommands) {
    m_Commands.SetBackend(&nn::gfx::GetDefaultCommandBackend());
}

void DrawState::SetRasterizer(const nn::gfx::RasterizerState& rasterizer) {
    if (m_pRasterizer == &rasterizer) return;
    m_Commands.SetRasterizerState(&rasterizer);
    m_pRasterizer = &rasterizer;
}

void DrawState::SetBlend(const nn::gfx::BlendState* pBlend) {
    if (m_pBlend == pBlend) return;
    m_Commands.SetBlendState(pBlend);
    m_pBlend = pBlend;
}

void DrawState::BindViewport(const Viewport& viewport) {
    m_Commands.SetViewports(0, 1, &viewport.rect.x);
    m_Commands.SetDepthRanges(0, 1, &viewport.depthNear);
}

void DrawState::BindScissor(const Scissor& scissor) { m_Commands.SetScissors(0, 1, &scissor.x); }

void DrawState::SetViewport(const Viewport& viewport) {
    if (m_HasViewport && m_Viewport == viewport) return;
    BindViewport(viewport);
    m_Viewport = viewport;
    m_HasViewport = true;
}

void DrawState::SetScissor(const Scissor& scissor) {
    if (m_HasScissor && m_Scissor == scissor) return;
    BindScissor(scissor);
    m_Scissor = scissor;
    m_HasScissor = true;
}

void DrawState::SetTarget(TargetBinder* pBinder) {
    if (m_pTarget == pBinder) return;
    EndTarget();
    m_pTarget = pBinder;
}

void DrawState::SetTarget(const ColorView* pView) {
    if (m_pTarget == &m_ViewTarget && m_ViewTarget.Shows(pView)) return;
    EndTarget();
    m_ViewTarget.Set(pView);
    m_pTarget = &m_ViewTarget;
}

void DrawState::SetTarget(Framebuffer& framebuffer, const agl::TextureData& texture) {
    EndTarget();
    m_TextureTarget.Start(framebuffer, texture);
    m_HasViewport = false;
    m_HasScissor = false;
    m_pTarget = &m_TextureTarget;
}

void DrawState::BeginTarget() {
    if (m_pTarget != nullptr) m_pTarget->Begin();
}

void DrawState::EndTarget() {
    if (m_pTarget != nullptr) m_pTarget->End();
}

void DrawState::MakeReadable() {
    EndTarget();
    m_Commands.Barrier(nn::gfx::BarrierBit_OrderPrimitives);
    EndTarget();
    m_Commands.Barrier(nn::gfx::BarrierBit_InvalidateTexture);
}

void DrawState::BarrierAfterCopy() {
    EndTarget();
    m_Commands.Barrier(nn::gfx::BarrierBit_InvalidateTexture);
}

void DrawState::Restore() {
    EndTarget();
    if (m_pRasterizer != nullptr) m_Commands.SetRasterizerState(m_pRasterizer);
    if (m_pBlend != nullptr) m_Commands.SetBlendState(m_pBlend);
    if (m_HasViewport) BindViewport(m_Viewport);
    if (m_HasScissor) BindScissor(m_Scissor);
}

void DrawState::Finish() {
    EndTarget();
    EndTarget();
    m_pTarget = nullptr;
}

void DrawState::BindQuadVertices(const GraphicsResource& resource) {
    m_Commands.SetVertexBuffer(0, resource.pQuad->vertices.address, GraphicsResource::VertexSize,
                               static_cast<usize>(resource.vertexCount) * GraphicsResource::VertexSize);
}

void DrawState::DrawQuads(const GraphicsResource& resource, s32 instanceCount, s32 baseInstance) {
    BeginTarget();
    m_Commands.DrawIndexed(resource.topology, nn::gfx::IndexFormat_Uint16, resource.pQuad->indices.address, resource.indexCount,
                           instanceCount, 0, baseInstance);
}

}  // namespace ui2d
