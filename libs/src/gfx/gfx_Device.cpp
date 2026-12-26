#include "nn/gfx/gfx_Device.h"

#include "vk/vk_Device.h"

namespace nn::gfx {

void (*g_pBeforeDevice)() = nullptr;

u32 GetDeviceFeatures(const NvnDeviceObject*) {
    u32 features = 0;
    if (vk::GetDeviceInteger(DeviceInfo::SupportsAstcFormats) != 0) features |= Device::Feature_AstcFormats;
    if (vk::GetDeviceInteger(DeviceInfo::SupportsDebugLayer) != 0) features |= Device::Feature_DebugLayer;
    return features;
}

}  // namespace nn::gfx
