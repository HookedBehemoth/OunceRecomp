#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_CommandList.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/gfx/gfx_PoolRole.h"
#include "nvn/nvn_Object.h"
#include "nn/types.h"

namespace vk {
class MemoryPool;
}  // namespace vk

namespace nn::gfx {

class Device;

class ResourceBackend {
public:
    virtual ~ResourceBackend() = default;

    // Device / descriptor handles
    virtual u32 GetDeviceInteger(const Device* pDevice, u32 info) = 0;
    /// nvnDeviceGetInteger of an NVN device: the value stays as it was where NVN writes none
    virtual void NvnDeviceGetInteger(const NvnDeviceObject* pNvnDevice, u32 info, s32* pValue) = 0;
    /// nvnDeviceRegisterFastClearColor: whether the colour is one of the device's fast clears of the NVN format
    virtual bool NvnDeviceRegisterFastClearColor(NvnDeviceObject* pNvnDevice, const f32* pColor, nvn::Format format) = 0;
    virtual void NvnDeviceSetWindowOriginMode(NvnDeviceObject* pNvnDevice, WindowOriginMode mode) = 0;
    virtual void NvnDeviceSetDepthMode(NvnDeviceObject* pNvnDevice, DepthMode mode) = 0;

    // Device
    /// nvnBootstrapLoader: the NVN proc of the name (0: none)
    virtual u64 BootstrapLoader(const char* pName) = 0;
    /// An NVN device's builder, its flags, and the device made of it (nvnDeviceInitialize: whether it was)
    virtual void DeviceBuilderSetDefaults(NvnDeviceBuilderObject* pBuilder) = 0;
    virtual void DeviceBuilderSetFlags(NvnDeviceBuilderObject* pBuilder, DeviceFlag flags) = 0;
    virtual bool DeviceInitialize(NvnDeviceObject* pDevice, const NvnDeviceBuilderObject* pBuilder) = 0;
    /// NVN's debug layer's callback (the game's code), for the device and for all
    virtual void DeviceInstallDebugCallback(NvnDeviceObject* pDevice, engine::GuestCode callback, u64 userData,
                                            bool enable) = 0;
    virtual void InstallGlobalDebugCallback(engine::GuestCode callback, u64 userData) = 0;
    virtual u64 DeviceGetTimestampInNanoseconds(const Device* pDevice, const void* pCounterData) { return 0; }
};

ResourceBackend& GetResourceBackend();
void SetResourceBackend(ResourceBackend* pBackend);

}  // namespace nn::gfx
