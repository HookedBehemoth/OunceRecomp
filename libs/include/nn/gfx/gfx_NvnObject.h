#pragma once

// NVN's objects as storage of their sizes and its values, for nn::gfx's backend's callers (nvn/nvn_Object.h,
// nvn/nvn_Enum.h)
#include "nn/types.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Object.h"
#include "vk/vk_Texture.h"
#include "vk/vk_TextureView.h"

namespace nn::gfx {
using NvnDeviceBuilderObject = ::NvnDeviceBuilderObject;
/// NVN's values, as nn::gfx's backend takes them
using NvnFormat = ::nvn::Format;
using NvnTextureFlags = ::nvn::TextureFlags;
using NvnMemoryPoolFlags = ::nvn::MemoryPoolFlags;
using NvnTextureTarget = ::nvn::TextureTarget;
using NvnCopyFlags = ::nvn::CopyFlags;
using NvnTextureSwizzle = ::nvn::TextureSwizzle;
using NvnTextureDepthStencilMode = ::nvn::TextureDepthStencilMode;
}  // namespace nn::gfx
