// The descriptors that a texture's or a sampler's handle names (libs/src/vk/vk_pool.cpp)
#pragma once

#include "nn/gfx/gfx_SamplerState.h"
#include "nn/types.h"

namespace vk {

class Texture;
class TextureView;

/// The descriptors: from now on a handle with the id is this texture (with its view, or whole: null) or this sampler, which
/// is copied. Any thread; two registrations of one id are ordered by the caller
void RegisterTexture(s32 id, const Texture* pTexture, const TextureView* pView);
void RegisterSampler(s32 id, const nn::gfx::SamplerState& sampler);

}  // namespace vk
