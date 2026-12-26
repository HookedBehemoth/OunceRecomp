// A view: the part of a texture that a descriptor, a target or a copy takes, and how it reads it.
#pragma once

#include "nn/types.h"
#include "nvn/nvn_Enum.h"

namespace vk {

/// A view in the room the game's code gives NVN's (16 bytes, 4-aligned: words on a stack, and in nn::gfx::TextureView). All
/// zero, it is the whole texture; each part that is set takes the texture's place
class TextureView {
public:
    void SetTarget(nvn::TextureTarget target) {
        m_HasTarget = 1;
        m_Target = static_cast<u8>(target);
    }
    void SetFormat(nvn::Format format) {
        m_HasFormat = 1;
        m_Format = static_cast<u16>(format);
    }
    /// (a count of 0: all from the first on. Fatal past 255)
    void SetLevels(s32 first, s32 count);
    /// (the same, past 65535)
    void SetLayers(s32 first, s32 count);
    void SetSwizzle(nvn::TextureSwizzle r, nvn::TextureSwizzle g, nvn::TextureSwizzle b, nvn::TextureSwizzle a);
    /// Fatal for the stencil: no view of it is made
    void SetDepthStencilMode(nvn::TextureDepthStencilMode mode);

    bool HasTarget() const { return m_HasTarget != 0; }
    bool HasFormat() const { return m_HasFormat != 0; }
    bool HasLevels() const { return m_HasLevels != 0; }
    bool HasLayers() const { return m_HasLayers != 0; }
    bool HasSwizzle() const { return m_HasSwizzle != 0; }
    /// (0 where they are not set)
    nvn::TextureTarget GetTarget() const { return static_cast<nvn::TextureTarget>(m_Target); }
    nvn::Format GetFormat() const { return static_cast<nvn::Format>(m_Format); }
    u32 GetFirstLevel() const { return m_FirstLevel; }
    u32 GetLevelCount() const { return m_LevelCount; }
    u32 GetFirstLayer() const { return m_FirstLayer; }
    u32 GetLayerCount() const { return m_LayerCount; }
    nvn::TextureSwizzle GetSwizzle(s32 channel) const { return static_cast<nvn::TextureSwizzle>(m_Swizzle[channel]); }

private:
    friend struct TextureViewLayoutAssert;

    u8 m_HasLevels : 1;
    u8 m_HasLayers : 1;
    u8 m_HasFormat : 1;
    u8 m_HasTarget : 1;
    u8 m_HasSwizzle : 1;
    u8 m_Unused : 3;
    u8 m_FirstLevel;
    u8 m_LevelCount;
    u8 m_Target;
    u16 m_FirstLayer;
    u16 m_LayerCount;
    alignas(4) u16 m_Format;
    u8 m_Swizzle[4];
    u8 m_Reserved[2];
};
static_assert(sizeof(TextureView) == 0x10 && alignof(TextureView) == 4);
/// (ounce reads the views of a frame's records: vk_dlist.cpp)
struct TextureViewLayoutAssert {
    static_assert(NN_OFFSETOF(TextureView, m_FirstLevel) == 1);
    static_assert(NN_OFFSETOF(TextureView, m_FirstLayer) == 4);
    static_assert(NN_OFFSETOF(TextureView, m_Format) == 8);
    static_assert(NN_OFFSETOF(TextureView, m_Swizzle) == 10);
};

}  // namespace vk
