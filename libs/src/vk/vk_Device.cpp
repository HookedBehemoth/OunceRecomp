#include "vk_Device.h"

#include <atomic>
#include <iterator>

#include "host/host_Log.h"
#include "nn/util/util_BitUtil.h"

namespace vk {

namespace {

/// By nn::gfx::DeviceInfo: what the driver's nvnDeviceGetInteger (sdk+0x65b680) gave for each number, run on a zeroed device.
/// The few that it reads from the device's state (0 there) have the first Switch's value. The API's version is 231.40: the
/// game leaves its graphics alone below it
constexpr s32 kIntegers[] = {
    231, 40, 14, 65536, 256, 8, 32, 4,   // 0x00
    16, 32, 16, 4, 4, 4, 32, 32,   // 0x08
    32, 256, 256, 4, 8, 512, 256, 2,   // 0x10
    256, 4096, 16384, 16, 1024, 1024, 64, 1024,   // 0x18
    2147483647, 65535, 65535, 8, 1048576, 4096, 16, 4096,   // 0x20
    1, 1, 1, 262144, 16, 2048, 201, 201,   // 0x28
    20, 5, 1, 8, 8, 4, 32, 128,   // 0x30
    32, 128, 65536, 1, 4, 16384, 134217728, 2048,   // 0x38
    16384, 16384, 1, 1, 1, 1, 5, 1,   // 0x40
    1, 1, 1, 1, 1, 16, 2048, 32,   // 0x48
    4096, 65536, 65536, 256, 16384, 262144, 4096, 1,   // 0x50
    4, 2, 0, 4096, 16384, 4096, 128, 32,   // 0x58
    65535, 1, 0, 256, 16, 65535, 65535, 256,   // 0x60
    1, 16, 16, 16, 1, 1, 1, 256,   // 0x68
    0, 16, 8, 16, 32, 31, 536870912, 16777216,   // 0x70
    16777216, 1073741824, 32, 1, 64, 0, 1, 2147483647,   // 0x78
    32, 32, 4194303, 512, 256, 32, 16383, 0,   // 0x80
    8, 0, 0, 4, 256, 16, 0, 1,   // 0x88
    31, 0, 64, 1, 58368, 24576, 0, 256,   // 0x90
    262144, 0, 0, 0, 201, 14, 201, 20,   // 0x98
    163840, 8, 4, 256, 256, 4, 65536, 201,   // 0xa0
    5, 1, 0, 63, 1, 0, 1, 0,   // 0xa8
    4096, 32768, 0, 0, 0, 0, 0, 0,   // 0xb0
    0, 0, 0, 0, 0, 0, 0, 0,   // 0xb8
};
static_assert(std::size(kIntegers) == 0xc0);

constinit std::atomic<nn::gfx::DepthMode> s_DepthMode{nn::gfx::DepthMode::NearIsMinusW};

}  // namespace

s32 GetDeviceInteger(nn::gfx::DeviceInfo info) {
    const u32 number = nn::util::ToUnderlying(info);
    if (number >= std::size(kIntegers)) host::Fatal("the device is asked for its property %#x", number);
    return kIntegers[number];
}

void SetDepthMode(nn::gfx::DepthMode mode) {
    if (s_DepthMode.exchange(mode, std::memory_order_relaxed) == mode) return;
    host::Log("vk: the depth mode is another than the prepared shaders were made for: their vertex stages draw wrong");
}

nn::gfx::DepthMode GetDepthMode() { return s_DepthMode.load(std::memory_order_relaxed); }

}  // namespace vk
