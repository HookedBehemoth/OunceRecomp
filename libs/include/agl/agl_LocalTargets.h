#pragma once

#include <algorithm>

#include "agl/agl_DrawRecord.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"

namespace agl::record {

struct Size {
    f32 width = 1.0f;
    f32 height = 1.0f;
};

inline Size GetSize(const RenderTarget& target) {
    constexpr u16 k2dArray = 3;
    const u32 level = target.GetMipLevel() & 31u;
    const u32 least = target.GetImageDimension() == k2dArray ? target.GetHeight() : 1u;
    return {static_cast<f32>(std::max<u32>(target.GetWidth() >> level, 1)), static_cast<f32>(std::max<u32>(target.GetHeight() >> level, least))};
}

/// The buffer ends as its class says
inline void EndBuffer(DrawHolder& holder, RenderBuffer& buffer) {
    constexpr usize kEndSlot = 0x28 / 8;
    void* pCode = engine::GetVirtual(&buffer, kEndSlot);
    if (pCode == engine::GetAddresses().pRenderBufferEnd) {
        PopTarget(holder);
    } else {
        engine::GetCalls().render_buffer_end(pCode, &buffer, &holder);
    }
}

/// A buffer of targets on the stack, and its whole area as a viewport
struct LocalBuffer {
    LocalBuffer() {
        *reinterpret_cast<u64*>(&buffer) = reinterpret_cast<u64>(engine::GetAddresses().pRenderBufferVtable) + kVirtualTableHeader;
        buffer.SetVirtualSize(1.0f, 1.0f);
        buffer.SetPhysicalArea(0.0f, 0.0f, 1.0f, 1.0f);
    }
    void SetSize(Size size) {
        buffer.SetVirtualSize(size.width, size.height);
        buffer.SetPhysicalArea(0.0f, 0.0f, size.width, size.height);
        viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + kVirtualTableHeader;
        viewport.bounds = CalcViewportBounds(size.width, size.height, *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    }
    /// The targets bound and, as the flags ask, cleared
    void Begin(DrawHolder& holder, u32 used, u32 cleared, const RenderBufferClearValues& values) {
        SetViewport(holder, viewport, buffer);
        SetUpTargets(holder, buffer, viewport, used, cleared, values);
    }

    RenderBuffer buffer;
    Viewport viewport;
};

/// A target on the stack; the reference to its texture is given back at its end
template <typename Target>
class LocalTarget {
public:
    explicit LocalTarget(const void* pVirtuals) {
        m_Storage.pVirtuals = static_cast<u8*>(const_cast<void*>(pVirtuals)) + kVirtualTableHeader;
    }
    ~LocalTarget() { SetShown(m_Storage.texture, ShownTexture{}); }
    LocalTarget(const LocalTarget&) = delete;
    LocalTarget& operator=(const LocalTarget&) = delete;

    void SetTexture(const void* pTexture) {
        SetTargetTexture(Get(), GetShown(*static_cast<const DynamicTexture*>(pTexture)));
    }
    Target& Get() { return reinterpret_cast<Target&>(m_Storage); }

private:
    struct Storage {
        Storage() { texture.maxLevels = 1; }

        void* pVirtuals = nullptr;
        ShownTexture texture;   // +0x08
        u8 view[0x10] = {};             // +0xc8
        u32 viewUpdate = 0xff;          // +0xd8
        u16 layer = 0;
        u8 level = 0;
        u8 unkdf = 0;
        u8 unke0[0x28] = {0, 0, 0, 0, 0, 8};
    };
    static_assert(NN_OFFSETOF(Storage, viewUpdate) == 0xd8);
    static_assert(sizeof(Storage) == 0x108);

    Storage m_Storage;
};

class LocalColorTarget : public LocalTarget<RenderTargetColor> {
public:
    LocalColorTarget() : LocalTarget(engine::GetAddresses().pColorTargetVtable) {}
};

class LocalDepthTarget : public LocalTarget<RenderTargetDepth> {
public:
    LocalDepthTarget() : LocalTarget(engine::GetAddresses().pDepthTargetVirtuals) {}
};

}  // namespace agl::record
