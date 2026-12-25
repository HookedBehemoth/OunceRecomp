// The device that the game asks about: the Switch 2's, whatever the PC's is.
#pragma once

#include "nn/gfx/gfx_Enum.h"
#include "nn/types.h"

namespace vk {

/// What the console's driver answers. Fatal for a number it does not know
s32 GetDeviceInteger(nn::gfx::DeviceInfo info);

/// The clip space's depth range that the shaders are translated for. From the start it is the game's, near at minus w: the
/// shaders that are prepared before the game makes its device are translated for it
void SetDepthMode(nn::gfx::DepthMode mode);
nn::gfx::DepthMode GetDepthMode();

/// A counter as the GPU writes it
struct CounterData {
    u64 value;
    u64 timestamp;   // (the console's GPU ticks, 19.2 MHz)

    u64 GetNanoseconds() const { return timestamp / 12 * 625 + timestamp % 12 * 625 / 12; }
};
static_assert(sizeof(CounterData) == 0x10);

}  // namespace vk
