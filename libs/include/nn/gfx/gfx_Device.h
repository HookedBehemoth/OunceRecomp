#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nvn/nvn_Object.h"

namespace nn::gfx {

/// Called where the game loads NVN's procs, before it makes its device (a twin or a coverage build fills their slots:
/// libs/src/ounce/ounce_NvnProcs.cpp); null: nothing
extern void (*g_pBeforeDevice)();

/// nn::gfx's device over NVN, as sead's graphics makes it (agl::GraphicsDevice::CreateDescriptorPools)
class Device {
public:
    /// What the NVN device supports (Feature_*)
    static constexpr u32 Feature_AstcFormats = 1u << 0;   // NVN_DEVICE_INFO_SUPPORTS_ASTC_FORMATS
    static constexpr u32 Feature_DebugLayer = 1u << 1;    // NVN_DEVICE_INFO_SUPPORTS_DEBUG_LAYER

    NvnDeviceObject* pNvnDevice;  // +0x0000
    u8 reserved0008[0x3000];
    bool isInitialized;         // +0x3008
    u8 reserved3009[3];
    u32 features;               // +0x300c: Feature_*
    u8 reserved3010[8];
};
static_assert(NN_OFFSETOF(Device, isInitialized) == 0x3008);
static_assert(NN_OFFSETOF(Device, features) == 0x300c);
static_assert(sizeof(Device) == 0x3018);

/// The NVN device's features (Device::Feature_*)
GUEST_REPLACE() u32 GetDeviceFeatures(const NvnDeviceObject* pNvnDevice);

}  // namespace nn::gfx
