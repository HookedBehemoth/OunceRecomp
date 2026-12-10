#pragma once

#include "agl/agl_DrawRecord.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "nn/util/util_MinMax.h"

namespace agl::record {

struct Size {
    f32 width = 1.0f;
    f32 height = 1.0f;
};

inline Size GetSize(const RenderTarget& target) {
    constexpr u16 k2dArray = 3;
    const u32 level = target.GetMipLevel() & 31u;
    const u32 least = target.GetImageDimension() == k2dArray ? target.GetHeight() : 1u;
    return {static_cast<f32>(nn::util::Max<u32>(target.GetWidth() >> level, 1)), static_cast<f32>(nn::util::Max<u32>(target.GetHeight() >> level, least))};
}

/// A buffer of targets on the stack, and its whole area as a viewport
struct LocalBuffer {
    LocalBuffer() {
        buffer.SetVtable(engine::pRenderBufferVtable + 2);
        buffer.SetVirtualSize(1.0f, 1.0f);
        buffer.SetPhysicalArea(0.0f, 0.0f, 1.0f, 1.0f);
    }
    void SetSize(Size size) {
        buffer.SetVirtualSize(size.width, size.height);
        buffer.SetPhysicalArea(0.0f, 0.0f, size.width, size.height);
        viewport.vtable = GetViewportVirtuals();
        viewport.bounds = CalcViewportBounds(size.width, size.height, agl::s_ViewportMode);
    }
    /// The targets bound and, as the flags ask, cleared
    void Begin(DrawHolder& holder, u32 used, u32 cleared, const RenderBufferClearValues& values) {
        SetViewport(viewport, holder, buffer);
        SetUpTargets(buffer, holder, viewport, used, cleared, values);
    }

    RenderBuffer buffer;
    Viewport viewport;
};

/// A target on the stack; the reference to its texture is given back at its end
template <typename Target>
class LocalTarget {
public:
    explicit LocalTarget(const void* pVirtuals) {
        m_Target.pVirtuals = static_cast<const u8*>(pVirtuals) + kVirtualTableHeader;
        m_Target.texture.maxLevels = 1;
        if constexpr (sizeof(Target) >= 0x108) m_Target.zcullAlignment = 0x800;
    }
    ~LocalTarget() { SetShown(m_Target.texture, ShownTexture{}); }
    LocalTarget(const LocalTarget&) = delete;
    LocalTarget& operator=(const LocalTarget&) = delete;

    void SetTexture(const void* pTexture) {
        SetTargetTexture(Get(), GetShown(*static_cast<const DynamicTexture*>(pTexture)));
    }
    Target& Get() { return m_Target; }

private:
    Target m_Target;
};

class LocalColorTarget : public LocalTarget<RenderTargetColor> {
public:
    LocalColorTarget() : LocalTarget(engine::pColorTargetVtable) {}
};

class LocalDepthTarget : public LocalTarget<RenderTargetDepth> {
public:
    LocalDepthTarget() : LocalTarget(engine::pDepthTargetVirtuals) {}
};

}  // namespace agl::record
