#include "nn/gfx/gfx_Window.h"

#include "engine/engine_System.h"
#include "nn/gfx/gfx_Queue.h"
#include "ounce/ounce_Presents.h"

namespace nn::gfx {

Window::Window(s32 textureCount, vk::Texture* const* ppTextures) : m_TextureCount(textureCount), m_ActiveCount(textureCount) {
    if (textureCount < 2 || textureCount > MaxTextureCount) engine::Fatal("gfx: a window of fewer than 2 or more than 4 textures");
    for (s32 i = 0; i < textureCount; ++i) m_pTextures[i] = ppTextures[i];
}

s32 Window::AcquireTexture() {
    if (__builtin_expect(g_pBeforeSubmission != nullptr, 0)) g_pBeforeSubmission();
    const s32 texture = static_cast<s32>(m_AcquireCount++ % static_cast<u32>(m_ActiveCount));
    ounce::WaitForWindowTexture(m_ActiveCount);
    return texture;
}

void Window::Present(Queue& queue, s32 texture) {
    if (texture < 0 || texture >= m_TextureCount) engine::Fatal("gfx: a present of a texture the window does not have");
    queue.Present(m_pTextures[texture], m_Crop);
    ounce::FinishPresent();
}

void Window::SetActiveTextureCount(s32 count) {
    if (count < 2 || count > m_TextureCount) engine::Fatal("gfx: a window's active textures are 2 to all of them");
    m_ActiveCount = count;
}

void Window::SetCrop(s32 x, s32 y, s32 width, s32 height) {
    m_Crop[0] = x;
    m_Crop[1] = y;
    m_Crop[2] = width;
    m_Crop[3] = height;
}

void Window::SetPresentInterval(s32 vsyncs) {
    if (__builtin_expect(g_pBeforeSubmission != nullptr, 0)) g_pBeforeSubmission();
    ounce::SetPresentInterval(vsyncs);
}

}  // namespace nn::gfx
