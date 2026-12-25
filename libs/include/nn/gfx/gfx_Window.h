#pragma once

#include "nn/types.h"

namespace vk {
class Texture;
}  // namespace vk

namespace nn::gfx {

class Queue;

/// The window: textures that are drawn and presented by turns
class Window {
public:
    static constexpr s32 MaxTextureCount = 4;

    Window(s32 textureCount, vk::Texture* const* ppTextures);

    /// The next of the active textures; waits until the display has it free
    s32 AcquireTexture();
    void Present(Queue& queue, s32 texture);
    /// The textures that take turns, at least two
    void SetActiveTextureCount(s32 count);
    /// The part of a texture that is shown (a width of 0: the whole)
    void SetCrop(s32 x, s32 y, s32 width, s32 height);
    /// The vsyncs a frame is to be shown for
    void SetPresentInterval(s32 vsyncs);

private:
    const vk::Texture* m_pTextures[MaxTextureCount] = {};
    s32 m_TextureCount;
    s32 m_ActiveCount;
    u32 m_AcquireCount = 0;
    s32 m_Crop[4] = {};
};

}  // namespace nn::gfx
