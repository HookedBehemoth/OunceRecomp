#pragma once

#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_Layer.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/types.h"
#include "ui2d/ui2d_Pane.h"
#include "ui2d/ui2d_Resources.h"
#include "ui2d/ui2d_View.h"

namespace ui2d {

struct CaptureTexture;

/// A color target's head: the texture and how it is seen (nn::gfx::ColorTargetView)
struct ColorView {
    u8 state = 0;
    u8 reserved01[7] = {};
    const NvnTextureObject* pNvnTexture = nullptr;           // +0x08
    const NvnTextureViewObject* pNvnTextureView = nullptr;   // +0x10
};
static_assert(sizeof(ColorView) == 0x18);

struct Viewport {
    Rect rect;
    f32 depthNear = 0.0f;
    f32 depthFar = 1.0f;
    u64 reserved18[3] = {};

    bool operator==(const Viewport& other) const;
};
static_assert(sizeof(Viewport) == 0x30);

struct Scissor {
    s32 x = 0;
    s32 y = 0;
    s32 width = 0;
    s32 height = 0;
    u64 reserved10[2] = {};

    bool operator==(const Scissor& other) const;
};
static_assert(sizeof(Scissor) == 0x20);

/// A pixel rectangle of a texture (nn::gfx::TextureCopyRegion)
struct CopyRegion {
    s32 x = 0;
    s32 y = 0;
    s32 z = 0;
    s32 width = 1;
    s32 height = 1;
    s32 depth = 1;
    u16 level = 0;
    s32 layer = 0;
    s32 layerCount = 1;

    /// The pixels of the rectangle, at least one; from 0 on
    static CopyRegion FromRect(const Rect& rect);
};

/// A color target the layouts draw into: set before the first draw, left before copies and barriers
class TargetBinder {
public:
    virtual void Begin() = 0;
    virtual void End() = 0;

protected:
    ~TargetBinder() = default;
};

/// The frame: what the layouts are drawn into, and where in it
class Framebuffer {
public:
    Framebuffer(nn::gfx::CommandBuffer& gameCommands, const agl::TextureData& target, const Viewport& viewport, const View& view)
        : m_GameCommands(gameCommands), m_Target(target), m_Viewport(viewport), m_View(view) {}

    /// A dynamic texture as the target
    void SetTarget(const agl::TextureData& texture);
    void LeaveTarget();
    void ClearTexture(const agl::TextureData& texture, const f32 color[4]);
    /// What is behind the rectangle copied to the texture
    void CopyTo(const agl::TextureData& texture, const Rect& rect);

private:
    nn::gfx::CommandBuffer& m_GameCommands;
    const agl::TextureData& m_Target;
    const Viewport& m_Viewport;
    const View& m_View;
};

/// The layer's own target
class LayerTargetBinder final : public TargetBinder {
public:
    /// The target is bound already
    LayerTargetBinder(agl::DrawHolder& holder, agl::RenderBuffer& buffer);
    void Begin() override { m_Begin.Begin(); }
    void End() override;

private:
    agl::lyr::TargetBegin m_Begin;
};

/// A color view of a capture
class ViewTargetBinder final : public TargetBinder {
public:
    explicit ViewTargetBinder(nn::gfx::CommandBuffer* pGameCommands) : m_pGameCommands(pGameCommands) {}
    void Begin() override;
    void End() override;
    void Set(const ColorView* pView) {
        m_pView = pView;
        m_IsBegun = false;
    }
    bool Shows(const ColorView* pView) const { return m_pView == pView; }

private:
    nn::gfx::CommandBuffer* m_pGameCommands;
    const ColorView* m_pView = nullptr;
    bool m_IsBegun = false;
};

/// A dynamic texture of a capture
class TextureTargetBinder final : public TargetBinder {
public:
    void Begin() override;
    void End() override;
    void Start(Framebuffer& framebuffer, const agl::TextureData& texture);

private:
    Framebuffer* m_pFramebuffer = nullptr;
    bool m_IsBegun = false;
};

/// The command buffer with the state that is bound
class DrawState {
public:
    explicit DrawState(nn::gfx::CommandBuffer& gameCommands);

    /// What is recorded goes here: after a draw to the target, EndTarget first
    nn::gfx::CommandBuffer& GetCommands() { return m_Commands; }
    nn::gfx::CommandBuffer& GetGameCommands() { return m_GameCommands; }
    NvnCommandBufferObject* GetNvn() const { return m_Commands.GetNativeCommandBuffer(); }

    void SetRasterizer(const nn::gfx::RasterizerState& rasterizer);
    void SetBlend(const nn::gfx::BlendState* pBlend);
    void SetViewport(const Viewport& viewport);
    void SetScissor(const Scissor& scissor);

    void SetTarget(TargetBinder* pBinder);
    void SetTarget(const ColorView* pView);
    void SetTarget(Framebuffer& framebuffer, const agl::TextureData& texture);
    void BeginTarget();
    void EndTarget();
    /// The drawn or copied texture can be read
    void MakeReadable();
    /// The barriers without the target left first
    void BarrierAfterCopy();
    /// Everything bound again, after other draws
    void Restore();
    void Finish();

    void BindQuadVertices(const GraphicsResource& resource);
    void DrawQuads(const GraphicsResource& resource, s32 instanceCount = 1, s32 baseInstance = 0);

private:
    void BindViewport(const Viewport& viewport);
    void BindScissor(const Scissor& scissor);

    nn::gfx::CommandBuffer& m_GameCommands;
    nn::gfx::CommandBuffer m_Commands;
    const nn::gfx::RasterizerState* m_pRasterizer = nullptr;
    const nn::gfx::BlendState* m_pBlend = nullptr;
    TargetBinder* m_pTarget = nullptr;
    Viewport m_Viewport;
    Scissor m_Scissor;
    bool m_HasViewport = false;
    bool m_HasScissor = false;
    TextureTargetBinder m_TextureTarget;
    ViewTargetBinder m_ViewTarget;
};

/// Copies pixels between textures
void CopyTexture(NvnCommandBufferObject* pNvnCommands, const NvnTextureObject* pToTexture, const CopyRegion& to,
                 const NvnTextureObject* pFromTexture, const CopyRegion& from);
/// The whole view is cleared
void ClearView(NvnCommandBufferObject* pNvnCommands, const ColorView& view, const f32 color[4]);
/// The rectangle as it stands in the viewport; isYDown: of a target whose first row is the top
Rect ProjectRect(const Rect& rect, const f32 (&matrix)[4][4], const Viewport& viewport, bool isYDown);

}  // namespace ui2d
