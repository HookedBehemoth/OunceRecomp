#include "nn/gfx/gfx_NvnBackend.h"

#include "nn/gfx/gfx_Buffer.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

namespace nn::gfx {
namespace {

// (a pool as the runtime's textures take it)
nvn_pool* ToNvn(vk::MemoryPool* pPool) { return reinterpret_cast<nvn_pool*>(pPool); }

class NvnResourceBackend final : public ResourceBackend {
public:

    u32 GetDeviceInteger(const Device* pDevice, u32 info) override {
        s32 value = 0;
        nvn::DeviceGetInteger(GetNvnDevice(pDevice), info, &value);
        return static_cast<u32>(value);
    }
    void NvnDeviceGetInteger(const NvnDeviceObject* pNvnDevice, u32 info, s32* pValue) override {
        nvn::DeviceGetInteger(pNvnDevice, info, pValue);
    }
    bool NvnDeviceRegisterFastClearColor(NvnDeviceObject* pNvnDevice, const f32* pColor, nvn::Format format) override {
        return (nvn::DeviceRegisterFastClearColor(pNvnDevice, pColor, nn::util::ToUnderlying(format)) & 0xffu) == 1u;
    }
    void NvnDeviceSetWindowOriginMode(NvnDeviceObject* pNvnDevice, WindowOriginMode mode) override {
        nvn::DeviceSetWindowOriginMode(pNvnDevice, static_cast<u32>(mode));
    }
    void NvnDeviceSetDepthMode(NvnDeviceObject* pNvnDevice, DepthMode mode) override {
        nvn::DeviceSetDepthMode(pNvnDevice, static_cast<u32>(mode));
    }

    u64 BootstrapLoader(const char* pName) override { return nvn::BootstrapLoader(pName); }
    void DeviceBuilderSetDefaults(NvnDeviceBuilderObject* pBuilder) override { nvn::DeviceBuilderSetDefaults(pBuilder); }
    void DeviceBuilderSetFlags(NvnDeviceBuilderObject* pBuilder, DeviceFlag flags) override {
        nvn::DeviceBuilderSetFlags(pBuilder, nn::util::ToUnderlying(flags));
    }
    bool DeviceInitialize(NvnDeviceObject* pDevice, const NvnDeviceBuilderObject* pBuilder) override {
        return nvn::DeviceInitialize(pDevice, pBuilder) != 0;
    }
    void DeviceInstallDebugCallback(NvnDeviceObject* pDevice, engine::GuestCode callback, u64 userData,
                                    bool enable) override {
        nvn::DeviceInstallDebugCallback(pDevice, static_cast<u64>(callback), userData, enable ? 1u : 0u);
    }
    void InstallGlobalDebugCallback(engine::GuestCode callback, u64 userData) override {
        nvn::InstallGlobalDebugCallback(static_cast<u64>(callback), userData);
    }
    u64 DeviceGetTimestampInNanoseconds(const Device* pDevice, const void* pCounterData) override {
        return nvn::DeviceGetTimestampInNanoseconds(GetNvnDevice(pDevice), pCounterData);
    }
};

NvnResourceBackend g_NvnResourceBackend;
ResourceBackend* g_pResourceBackend = &g_NvnResourceBackend;

}  // namespace

ResourceBackend& GetNvnResourceBackend() { return g_NvnResourceBackend; }
ResourceBackend& GetResourceBackend() { return *g_pResourceBackend; }
void SetResourceBackend(ResourceBackend* pBackend) {
    g_pResourceBackend = pBackend ? pBackend : &g_NvnResourceBackend;
}

}  // namespace nn::gfx
