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
    void InstallGlobalDebugCallback(engine::GuestCode, u64) override {} \
    u64 TextureBuilderGetZCullStorageSize(const NvnTextureBuilderObject*) override { return 0; } \
    s32 TextureBuilderGetStorageClass(const NvnTextureBuilderObject*) override { return 0; } \
    void TextureBuilderSetDevice(NvnTextureBuilderObject*, NvnDeviceObject*) override {} \
    void TextureBuilderSetDefaults(NvnTextureBuilderObject*) override {} \
    void TextureBuilderSetSize2D(NvnTextureBuilderObject*, s32, s32) override {} \
    void TextureBuilderSetTarget(NvnTextureBuilderObject*, u32) override {} \
    void TextureBuilderSetFormat(NvnTextureBuilderObject*, nn::gfx::NvnFormat) override {} \
    void TextureBuilderSetFlags(NvnTextureBuilderObject*, nn::gfx::NvnTextureFlags) override {} \
    void TextureBuilderSetStorage(NvnTextureBuilderObject*, NvnMemoryPoolObject*, s64) override {} \
    u64 TextureBuilderGetStorageSize(const NvnTextureBuilderObject*) override { return 0; } \
    u64 TextureBuilderGetStorageAlignment(const NvnTextureBuilderObject*) override { return 0; } \
    bool TextureInitialize(NvnTextureObject*, const NvnTextureBuilderObject*) override { return true; } \
    void TextureBuilderSetWidth(NvnTextureBuilderObject*, s32) override {} \
    void TextureBuilderSetHeight(NvnTextureBuilderObject*, s32) override {} \
    void TextureBuilderSetDepth(NvnTextureBuilderObject*, s32) override {} \
    void TextureBuilderSetLevels(NvnTextureBuilderObject*, s32) override {} \
    void TextureBuilderSetSamples(NvnTextureBuilderObject*, s32) override {} \
    void TextureBuilderSetStride(NvnTextureBuilderObject*, s64) override {} \
    void TextureBuilderSetPackagedTextureLayout(NvnTextureBuilderObject*, const NvnPackagedTextureLayoutObject*) override {} \
    u64 MemoryPoolGetBufferAddress(const NvnMemoryPoolObject*) override { return 0; } \
    u64 MemoryPoolGetSize(const NvnMemoryPoolObject*) override { return 0; } \
    void TextureBuilderSetSwizzle(NvnTextureBuilderObject*, u32, u32, u32, u32) override {} \
    void TextureBuilderSetDepthStencilMode(NvnTextureBuilderObject*, u32) override {} \
    void MemoryPoolSetDebugLabel(NvnMemoryPoolObject*, const char*) override {} \
    void MemoryPoolMapVirtual(NvnMemoryPoolObject*, s32, const void*) override {} \
