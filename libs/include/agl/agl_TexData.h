#pragma once

#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"

namespace agl {

struct TexData {
    u8 unk00[0x88] = {};
    const nn::gfx::TextureView* pView = nullptr;
    nn::gfx::DescriptorSlot slot{};
};
static_assert(NN_OFFSETOF(TexData, pView) == 0x88);
static_assert(NN_OFFSETOF(TexData, slot) == 0x90);
static_assert(sizeof(TexData) == 0x98);

}  // namespace agl
