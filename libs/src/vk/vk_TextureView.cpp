#include "vk_TextureView.h"

#include "host/host_Log.h"

namespace vk {

void TextureView::SetLevels(s32 first, s32 count) {
    if (first < 0 || count < 0 || first > 0xff || count > 0xff) host::Fatal("a texture view of levels %d, %d of them", first, count);
    m_HasLevels = 1;
    m_FirstLevel = static_cast<u8>(first);
    m_LevelCount = static_cast<u8>(count);
}

void TextureView::SetLayers(s32 first, s32 count) {
    if (first < 0 || count < 0 || first > 0xffff || count > 0xffff) host::Fatal("a texture view of layers %d, %d of them", first, count);
    m_HasLayers = 1;
    m_FirstLayer = static_cast<u16>(first);
    m_LayerCount = static_cast<u16>(count);
}

void TextureView::SetSwizzle(nvn::TextureSwizzle r, nvn::TextureSwizzle g, nvn::TextureSwizzle b, nvn::TextureSwizzle a) {
    const nvn::TextureSwizzle channels[] = {r, g, b, a};
    for (s32 i = 0; i < 4; ++i) {
        if (channels[i] > nvn::TextureSwizzle::A) host::Fatal("a texture view of swizzle %u", static_cast<u32>(channels[i]));
        m_Swizzle[i] = static_cast<u8>(channels[i]);
    }
    m_HasSwizzle = 1;
}

void TextureView::SetDepthStencilMode(nvn::TextureDepthStencilMode mode) {
    if (mode != nvn::TextureDepthStencilMode::Depth) host::Fatal("a texture view of the stencil");
}

}  // namespace vk
