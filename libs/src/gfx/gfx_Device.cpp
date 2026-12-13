#include "nn/gfx/gfx_Device.h"

#include "nn/gfx/gfx_ResourceBackend.h"

namespace nn::gfx {

namespace {

constexpr u32 kDeviceInfo_SupportsAstcFormats = 0x2a;
constexpr u32 kDeviceInfo_5a = 0x5a;

}  // namespace

u32 GetDeviceFeatures(const NvnDeviceObject* pNvnDevice) {
    ResourceBackend& gfx = GetResourceBackend();
    s32 value = 0;
    gfx.NvnDeviceGetInteger(pNvnDevice, kDeviceInfo_SupportsAstcFormats, &value);
    const bool astc = value != 0;
    // (the second answer into the same word, so 0 when NVN writes none)
    gfx.NvnDeviceGetInteger(pNvnDevice, kDeviceInfo_5a, &value);
    u32 features = astc ? Device::Feature_AstcFormats : 0u;
    if (value != 0) features |= Device::Feature_Info5a;
    return features;
}

}  // namespace nn::gfx
