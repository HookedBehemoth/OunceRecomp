#pragma once

// NVN's objects as storage of their sizes, for nn::gfx's backend's callers (nvn/nvn_Object.h)
#include "nn/types.h"
#include "nvn/nvn_Object.h"

namespace nn::gfx {
using NvnTextureBuilderObject = ::NvnTextureBuilderObject;
using NvnDeviceBuilderObject = ::NvnDeviceBuilderObject;
}  // namespace nn::gfx

/// An NVN object in the room the game's code gives it, which is more than its size (a builder in 0x100 bytes of a
/// stack, say). "= {}" zeroes the whole room, as the game does; without it the room is left as it is
template <typename T, usize Size>
union NvnObjectStorage {
    static_assert(sizeof(T) <= Size);
    u8 bytes[Size];
    T object;
};
