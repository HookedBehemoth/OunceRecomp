#pragma once

#include "nn/gfx/gfx_ResourceBackend.h"

// The ResourceBackend members the tests' backends answer with nothing: the descriptor pools', the samplers' and the
// shader code pools' NVN procs, which no test reaches (inside a mock backend's class, public)
#define TEST_RESOURCE_BACKEND_NVN_PROCS \
    void NvnDeviceGetInteger(const void*, u32, s32*) override {} \
    u64 TextureBuilderGetZCullStorageSize(const void*) override { return 0; } \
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
    void MemoryPoolSetDebugLabel(void*, const char*) override {} \
    void MemoryPoolMapVirtual(void*, s32, const void*) override {} \
