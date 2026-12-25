#pragma once

#include "nn/gfx/gfx_ResourceBackend.h"

// The ResourceBackend members the tests' backends answer with nothing: the descriptor pools', the samplers' and the
// shader code pools' NVN procs, which no test reaches (inside a mock backend's class, public)
#define TEST_RESOURCE_BACKEND_NVN_PROCS \
    void NvnDeviceGetInteger(const NvnDeviceObject*, u32, s32*) override {} \
    bool NvnDeviceRegisterFastClearColor(NvnDeviceObject*, const f32*, nn::gfx::NvnFormat) override { return false; } \
    void NvnDeviceSetWindowOriginMode(NvnDeviceObject*, nn::gfx::WindowOriginMode) override {} \
    void NvnDeviceSetDepthMode(NvnDeviceObject*, nn::gfx::DepthMode) override {} \
    u64 BootstrapLoader(const char*) override { return 0; } \
    void DeviceBuilderSetDefaults(NvnDeviceBuilderObject*) override {} \
    void DeviceBuilderSetFlags(NvnDeviceBuilderObject*, nn::gfx::DeviceFlag) override {} \
    bool DeviceInitialize(NvnDeviceObject*, const NvnDeviceBuilderObject*) override { return true; } \
    void DeviceInstallDebugCallback(NvnDeviceObject*, engine::GuestCode, u64, bool) override {} \
    void InstallGlobalDebugCallback(engine::GuestCode, u64) override {}
