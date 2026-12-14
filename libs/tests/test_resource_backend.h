#pragma once

#include "nn/gfx/gfx_ResourceBackend.h"

// The ResourceBackend members the tests' backends answer with nothing: the descriptor pools', the samplers' and the
// shader code pools' NVN procs, which no test reaches (inside a mock backend's class, public)
#define TEST_RESOURCE_BACKEND_NVN_PROCS \
    void NvnDeviceGetInteger(const NvnDeviceObject*, u32, s32*) override {} \
    bool NvnDeviceRegisterFastClearColor(NvnDeviceObject*, const f32*, nn::gfx::NvnFormat) override { return false; } \
    void NvnDeviceSetWindowOriginMode(NvnDeviceObject*, nn::gfx::WindowOriginMode) override {} \
    void NvnDeviceSetDepthMode(NvnDeviceObject*, nn::gfx::DepthMode) override {} \
    bool NvnSyncInitialize(NvnSyncObject*, NvnDeviceObject*) override { return true; } \
    void QueueBuilderSetDevice(NvnQueueBuilderObject*, NvnDeviceObject*) override {} \
    void QueueBuilderSetDefaults(NvnQueueBuilderObject*) override {} \
    void QueueBuilderSetFlags(NvnQueueBuilderObject*, nn::gfx::QueueFlags) override {} \
    void QueueBuilderSetCommandMemorySize(NvnQueueBuilderObject*, s64) override {} \
    void QueueBuilderSetComputeMemorySize(NvnQueueBuilderObject*, s64) override {} \
    void QueueBuilderSetControlMemorySize(NvnQueueBuilderObject*, s64) override {} \
    s64 QueueBuilderGetQueueMemorySize(const NvnQueueBuilderObject*) override { return 0; } \
    void QueueBuilderSetQueueMemory(NvnQueueBuilderObject*, u8*, s64) override {} \
    void QueueBuilderSetPrimaryQueue(NvnQueueBuilderObject*, NvnQueueObject*) override {} \
    bool QueueInitialize(NvnQueueObject*, const NvnQueueBuilderObject*) override { return true; } \
    void EventBuilderSetDefaults(NvnEventBuilderObject*) override {} \
    void EventBuilderSetStorage(NvnEventBuilderObject*, const NvnMemoryPoolObject*, s64) override {} \
    bool EventInitialize(NvnEventObject*, const NvnEventBuilderObject*) override { return true; } \
    u64 BootstrapLoader(const char*) override { return 0; } \
    void DeviceBuilderSetDefaults(NvnDeviceBuilderObject*) override {} \
    void DeviceBuilderSetFlags(NvnDeviceBuilderObject*, nn::gfx::DeviceFlag) override {} \
    bool DeviceInitialize(NvnDeviceObject*, const NvnDeviceBuilderObject*) override { return true; } \
    void DeviceInstallDebugCallback(NvnDeviceObject*, engine::GuestCode, u64, bool) override {} \
    void InstallGlobalDebugCallback(engine::GuestCode, u64) override {} \
    void QueueFinalize(NvnQueueObject*) override {} \
    void EventFinalize(NvnEventObject*) override {} \
    void NvnSyncFinalize(NvnSyncObject*) override {} \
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
    void SamplerBuilderSetDevice(NvnSamplerBuilderObject*, NvnDeviceObject*) override {} \
    void SamplerBuilderSetDefaults(NvnSamplerBuilderObject*) override {} \
    void SamplerBuilderSetMinMagFilter(NvnSamplerBuilderObject*, u32, u32) override {} \
    void SamplerBuilderSetWrapMode(NvnSamplerBuilderObject*, u32, u32, u32) override {} \
    void SamplerBuilderSetLodClamp(NvnSamplerBuilderObject*, f32, f32) override {} \
    void SamplerBuilderSetLodBias(NvnSamplerBuilderObject*, f32) override {} \
    void SamplerBuilderSetCompare(NvnSamplerBuilderObject*, u32, u32) override {} \
    void SamplerBuilderSetBorderColor(NvnSamplerBuilderObject*, const f32*) override {} \
    void SamplerBuilderSetMaxAnisotropy(NvnSamplerBuilderObject*, f32) override {} \
    void SamplerBuilderSetReductionFilter(NvnSamplerBuilderObject*, u32) override {} \
    bool SamplerInitialize(NvnSamplerObject*, const NvnSamplerBuilderObject*) override { return true; } \
    void SamplerGetMinMagFilter(const NvnSamplerObject*, u32*, u32*) override {} \
    void SamplerGetWrapMode(const NvnSamplerObject*, u32*, u32*, u32*) override {} \
    void SamplerGetLodClamp(const NvnSamplerObject*, f32*, f32*) override {} \
    f32 SamplerGetLodBias(const NvnSamplerObject*) override { return 0.0f; } \
    void SamplerGetCompare(const NvnSamplerObject*, u32*, u32*) override {} \
    void SamplerGetBorderColor(const NvnSamplerObject*, f32*) override {} \
    f32 SamplerGetMaxAnisotropy(const NvnSamplerObject*) override { return 0.0f; } \
    u32 SamplerGetReductionFilter(const NvnSamplerObject*) override { return 0; } \
    bool SamplerPoolInitialize(NvnSamplerPoolObject*, NvnMemoryPoolObject*, s64, s32) override { return true; } \
    bool TexturePoolInitialize(NvnTexturePoolObject*, NvnMemoryPoolObject*, s64, s32) override { return true; } \
    bool SamplerInitFiltered(NvnSamplerObject*, NvnDeviceObject*, u32, u32) override { return true; } \
    u64 MemoryPoolGetBufferAddress(const NvnMemoryPoolObject*) override { return 0; } \
    u64 MemoryPoolGetSize(const NvnMemoryPoolObject*) override { return 0; } \
    void TextureBuilderSetSwizzle(NvnTextureBuilderObject*, u32, u32, u32, u32) override {} \
    void TextureBuilderSetDepthStencilMode(NvnTextureBuilderObject*, u32) override {} \
    void MemoryPoolSetDebugLabel(NvnMemoryPoolObject*, const char*) override {} \
    void MemoryPoolMapVirtual(NvnMemoryPoolObject*, s32, const void*) override {} \
