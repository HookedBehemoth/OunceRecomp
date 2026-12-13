#pragma once

// NVN's objects as storage of their sizes, for nn::gfx's backend's callers (nvn/nvn_Object.h)
#include "nvn/nvn_Object.h"

namespace nn::gfx {
using NvnTextureBuilderObject = ::NvnTextureBuilderObject;
using NvnDeviceBuilderObject = ::NvnDeviceBuilderObject;
}  // namespace nn::gfx
