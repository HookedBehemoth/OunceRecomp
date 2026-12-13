#pragma once

#include "nn/gfx/gfx_ResourceBackend.h"

// The ResourceBackend members the tests' backends answer with nothing: the descriptor pools', the samplers' and the
// shader code pools' NVN procs, which no test reaches (inside a mock backend's class, public)
#define TEST_RESOURCE_BACKEND_NVN_PROCS \
    void NvnDeviceGetInteger(const void*, u32, s32*) override {} \
    bool NvnDeviceRegisterFastClearColor(void*, const f32*, u32) override { return false; } \
    void NvnDeviceSetWindowOriginMode(void*, nn::gfx::WindowOriginMode) override {} \
    void NvnDeviceSetDepthMode(void*, nn::gfx::DepthMode) override {} \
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
    u64 TextureBuilderGetZCullStorageSize(const void*) override { return 0; } \
    s32 TextureBuilderGetStorageClass(const NvnTextureBuilderObject*) override { return 0; } \
    void TextureBuilderSetDevice(void*, void*) override {} \
    void TextureBuilderSetDefaults(void*) override {} \
    void TextureBuilderSetSize2D(void*, s32, s32) override {} \
    void TextureBuilderSetTarget(void*, u32) override {} \
    void TextureBuilderSetFormat(void*, u32) override {} \
    void TextureBuilderSetFlags(void*, u32) override {} \
    void TextureBuilderSetStorage(void*, void*, s64) override {} \
    u64 TextureBuilderGetStorageSize(const void*) override { return 0; } \
    u64 TextureBuilderGetStorageAlignment(const void*) override { return 0; } \
    bool TextureInitialize(void*, const void*) override { return true; } \
    void TextureBuilderSetWidth(void*, s32) override {} \
    void TextureBuilderSetHeight(void*, s32) override {} \
    void TextureBuilderSetDepth(void*, s32) override {} \
    void TextureBuilderSetLevels(void*, s32) override {} \
    void TextureBuilderSetSamples(void*, s32) override {} \
    void TextureBuilderSetStride(void*, s64) override {} \
    void TextureBuilderSetPackagedTextureLayout(void*, const void*) override {} \
    void SamplerBuilderSetDevice(void*, void*) override {} \
    void SamplerBuilderSetDefaults(void*) override {} \
    void SamplerBuilderSetMinMagFilter(void*, u32, u32) override {} \
    void SamplerBuilderSetWrapMode(void*, u32, u32, u32) override {} \
    void SamplerBuilderSetLodClamp(void*, f32, f32) override {} \
    void SamplerBuilderSetLodBias(void*, f32) override {} \
    void SamplerBuilderSetCompare(void*, u32, u32) override {} \
    void SamplerBuilderSetBorderColor(void*, const f32*) override {} \
    void SamplerBuilderSetMaxAnisotropy(void*, f32) override {} \
    void SamplerBuilderSetReductionFilter(void*, u32) override {} \
    bool SamplerInitialize(void*, const void*) override { return true; } \
    void SamplerGetMinMagFilter(const void*, u32*, u32*) override {} \
    void SamplerGetWrapMode(const void*, u32*, u32*, u32*) override {} \
    void SamplerGetLodClamp(const void*, f32*, f32*) override {} \
    f32 SamplerGetLodBias(const void*) override { return 0.0f; } \
    void SamplerGetCompare(const void*, u32*, u32*) override {} \
    void SamplerGetBorderColor(const void*, f32*) override {} \
    f32 SamplerGetMaxAnisotropy(const void*) override { return 0.0f; } \
    u32 SamplerGetReductionFilter(const void*) override { return 0; } \
    bool SamplerPoolInitialize(void*, void*, s64, s32) override { return true; } \
    bool TexturePoolInitialize(void*, void*, s64, s32) override { return true; } \
    bool SamplerInitFiltered(void*, void*, u32, u32) override { return true; } \
    u64 MemoryPoolGetBufferAddress(const void*) override { return 0; } \
    u64 MemoryPoolGetSize(const void*) override { return 0; } \
    void TextureBuilderSetSwizzle(void*, u32, u32, u32, u32) override {} \
    void TextureBuilderSetDepthStencilMode(void*, u32) override {} \
    void MemoryPoolSetDebugLabel(void*, const char*) override {} \
    void MemoryPoolMapVirtual(void*, s32, const void*) override {} \
