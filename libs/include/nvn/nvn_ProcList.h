#pragma once

#include <stdint.h>

#include "nvn/nvn_Object.h"

// The NVN entry points the translated code calls (objects, memory, submission: a command goes to the renderer,
// The game's executable makes a function for each line (games/oot/patches/frame_spine.c) that calls the renderer's function
// of that name. Read as C and as C++

#define NVN_PROC_LIST(NVN_PROC) \
    NVN_PROC(void*, BufferMap, (const NvnBufferObject* pBuffer), pBuffer) \
    NVN_PROC(void, BufferFlushMappedRange, (const NvnBufferObject* pBuffer, int64_t offset, uint64_t size), pBuffer, offset, size) \
    NVN_PROC(void, BufferBuilderSetDevice, (NvnBufferBuilderObject* pBuilder, NvnDeviceObject* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, BufferBuilderSetDefaults, (NvnBufferBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, BufferBuilderSetStorage, (NvnBufferBuilderObject* pBuilder, NvnMemoryPoolObject* pPool, int64_t offset, uint64_t size), pBuilder, pPool, offset, size) \
    NVN_PROC(uint32_t, BufferInitialize, (NvnBufferObject* pBuffer, const NvnBufferBuilderObject* pBuilder), pBuffer, pBuilder) \
    NVN_PROC(void, BufferFinalize, (NvnBufferObject* pBuffer), pBuffer) \
    NVN_PROC(uint64_t, TextureBuilderGetZCullStorageSize, (const NvnTextureBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(int32_t, TextureBuilderGetStorageClass, (const NvnTextureBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(uint64_t, BufferGetAddress, (const NvnBufferObject* pBuffer), pBuffer) \
    NVN_PROC(void, TextureBuilderSetDevice, (NvnTextureBuilderObject* pBuilder, NvnDeviceObject* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, TextureBuilderSetDefaults, (NvnTextureBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, TextureBuilderSetTarget, (NvnTextureBuilderObject* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetWidth, (NvnTextureBuilderObject* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetHeight, (NvnTextureBuilderObject* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetDepth, (NvnTextureBuilderObject* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetLevels, (NvnTextureBuilderObject* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetFormat, (NvnTextureBuilderObject* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetSamples, (NvnTextureBuilderObject* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetDepthStencilMode, (NvnTextureBuilderObject* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetFlags, (NvnTextureBuilderObject* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetStride, (NvnTextureBuilderObject* pBuilder, int64_t stride), pBuilder, stride) \
    NVN_PROC(void, TextureBuilderSetSwizzle, (NvnTextureBuilderObject* pBuilder, uint32_t r, uint32_t g, uint32_t b, uint32_t a), pBuilder, r, g, b, a) \
    NVN_PROC(uint64_t, TextureBuilderGetStorageAlignment, (const NvnTextureBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(uint32_t, TextureBuilderGetFlags, (const NvnTextureBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(uint32_t, TextureGetFlags, (const NvnTextureObject* pTexture), pTexture) \
    NVN_PROC(void, TextureFinalize, (NvnTextureObject* pTexture), pTexture) \
    NVN_PROC(void, DeviceGetInteger, (const NvnDeviceObject* pDevice, uint32_t info, int32_t* pValue), pDevice, info, pValue) \
    NVN_PROC(void, DeviceSetWindowOriginMode, (NvnDeviceObject* pDevice, uint32_t mode), pDevice, mode) \
    NVN_PROC(void, DeviceSetDepthMode, (NvnDeviceObject* pDevice, uint32_t mode), pDevice, mode) \
    NVN_PROC(uint32_t, DeviceRegisterFastClearColor, (NvnDeviceObject* pDevice, const float* pColor, uint32_t format), pDevice, pColor, format) \
    NVN_PROC(void, TextureBuilderSetStorage, (NvnTextureBuilderObject* pBuilder, NvnMemoryPoolObject* pPool, int64_t offset), pBuilder, pPool, offset) \
    NVN_PROC(uint64_t, TextureBuilderGetStorageSize, (const NvnTextureBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, TextureBuilderSetPackagedTextureLayout, (NvnTextureBuilderObject* pBuilder, const NvnPackagedTextureLayoutObject* pLayout), pBuilder, pLayout) \
    NVN_PROC(uint32_t, TextureInitialize, (NvnTextureObject* pTexture, const NvnTextureBuilderObject* pBuilder), pTexture, pBuilder) \
    NVN_PROC(void, MemoryPoolInvalidateMappedRange, (NvnMemoryPoolObject* pPool, int64_t offset, uint64_t size), pPool, offset, size) \
    NVN_PROC(uint32_t, ProgramInitialize, (NvnProgramObject* pProgram, NvnDeviceObject* pDevice), pProgram, pDevice) \
    NVN_PROC(void, ProgramFinalize, (NvnProgramObject* pProgram), pProgram) \
    NVN_PROC(uint8_t, ProgramSetShaders, (NvnProgramObject* pProgram, int32_t count, const NvnShaderData* pShaders), pProgram, count, pShaders) \
    NVN_PROC(uint8_t, ProgramSetShadersExt, (NvnProgramObject* pProgram, int32_t count, const void* pShaders), pProgram, count, pShaders) \
    NVN_PROC(void, DeviceBuilderSetDefaults, (NvnDeviceBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, DeviceBuilderSetFlags, (NvnDeviceBuilderObject* pBuilder, uint32_t flags), pBuilder, flags) \
    NVN_PROC(uint32_t, DeviceInitialize, (NvnDeviceObject* pDevice, const NvnDeviceBuilderObject* pBuilder), pDevice, pBuilder) \
    NVN_PROC(void, DeviceInstallDebugCallback, (NvnDeviceObject* pDevice, uint64_t callback, uint64_t userData, uint32_t enable), pDevice, callback, userData, enable) \
    NVN_PROC(void, InstallGlobalDebugCallback, (uint64_t callback, uint64_t userData), callback, userData) \
    NVN_PROC(void, ProgramBuilderSetDefaults, (NvnProgramBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, ProgramBuilderSetDevice, (NvnProgramBuilderObject* pBuilder, NvnDeviceObject* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, ProgramBuilderSetShaders, (NvnProgramBuilderObject* pBuilder, int32_t count, const NvnShaderData* pShaders), pBuilder, count, pShaders) \
    NVN_PROC(uint8_t, ProgramInitializeFromBuilder, (NvnProgramObject* pProgram, const NvnProgramBuilderObject* pBuilder), pProgram, pBuilder) \
    NVN_PROC(void, TextureViewSetTarget, (NvnTextureViewObject* pView, uint32_t target), pView, target) \
    NVN_PROC(void, TextureViewSetSwizzle, (NvnTextureViewObject* pView, uint32_t r, uint32_t g, uint32_t b, uint32_t a), pView, r, g, b, a) \
    NVN_PROC(void, TextureViewSetDefaults, (NvnTextureViewObject* pView), pView) \
    NVN_PROC(void, TextureViewSetLevels, (NvnTextureViewObject* pView, int32_t base, int32_t count), pView, base, count) \
    NVN_PROC(void, TextureViewSetLayers, (NvnTextureViewObject* pView, int32_t first, int32_t count), pView, first, count) \
    NVN_PROC(uint32_t, TextureGetTarget, (const NvnTextureObject* pTexture), pTexture) \
    NVN_PROC(int32_t, TextureGetDepth, (const NvnTextureObject* pTexture), pTexture) \
    NVN_PROC(uint8_t, TextureViewGetLevels, (const NvnTextureViewObject* pView, int32_t* pBase, int32_t* pCount), pView, pBase, pCount) \
    NVN_PROC(uint8_t, TextureViewGetLayers, (const NvnTextureViewObject* pView, int32_t* pFirst, int32_t* pCount), pView, pFirst, pCount) \
    NVN_PROC(uint8_t, TextureViewGetTarget, (const NvnTextureViewObject* pView, uint32_t* pTarget), pView, pTarget) \
    NVN_PROC(int32_t, TextureGetWidth, (const NvnTextureObject* pTexture), pTexture) \
    NVN_PROC(int32_t, TextureGetHeight, (const NvnTextureObject* pTexture), pTexture) \
    NVN_PROC(uint32_t, TextureGetFormat, (const NvnTextureObject* pTexture), pTexture) \
    NVN_PROC(uint64_t, TextureGetTextureAddress, (const NvnTextureObject* pTexture), pTexture) \
    NVN_PROC(void, TextureViewSetDepthStencilMode, (NvnTextureViewObject* pView, uint32_t mode), pView, mode) \
    NVN_PROC(void, TextureWriteTexels, (const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const NvnCopyRegion* pRegion, const void* pTexels), pTexture, pView, pRegion, pTexels) \
    NVN_PROC(void, TextureReadTexels, (const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const NvnCopyRegion* pRegion, void* pTexels), pTexture, pView, pRegion, pTexels) \
    NVN_PROC(void, TextureFlushTexels, (const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const NvnCopyRegion* pRegion), pTexture, pView, pRegion) \
    NVN_PROC(void, TextureInvalidateTexels, (const NvnTextureObject* pTexture, const NvnTextureViewObject* pView, const NvnCopyRegion* pRegion), pTexture, pView, pRegion) \
    NVN_PROC(void, TextureViewSetFormat, (NvnTextureViewObject* pView, uint32_t format), pView, format) \
    NVN_PROC(void, MemoryPoolBuilderSetDefaults, (NvnMemoryPoolBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, MemoryPoolBuilderSetDevice, (NvnMemoryPoolBuilderObject* pBuilder, NvnDeviceObject* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, MemoryPoolBuilderSetFlags, (NvnMemoryPoolBuilderObject* pBuilder, uint32_t flags), pBuilder, flags) \
    NVN_PROC(void, MemoryPoolBuilderSetStorage, (NvnMemoryPoolBuilderObject* pBuilder, void* pMemory, uint64_t size), pBuilder, pMemory, size) \
    NVN_PROC(uint32_t, MemoryPoolInitialize, (NvnMemoryPoolObject* pPool, const NvnMemoryPoolBuilderObject* pBuilder), pPool, pBuilder) \
    NVN_PROC(void, MemoryPoolFinalize, (NvnMemoryPoolObject* pPool), pPool) \
    NVN_PROC(uint32_t, MemoryPoolGetFlags, (NvnMemoryPoolObject* pPool), pPool) \
    NVN_PROC(void*, MemoryPoolMap, (const NvnMemoryPoolObject* pPool), pPool) \
    NVN_PROC(uint64_t, MemoryPoolGetBufferAddress, (const NvnMemoryPoolObject* pPool), pPool) \
    NVN_PROC(uint64_t, MemoryPoolGetSize, (const NvnMemoryPoolObject* pPool), pPool) \
    NVN_PROC(void, MemoryPoolFlushMappedRange, (NvnMemoryPoolObject* pPool, int64_t offset, uint64_t size), pPool, offset, size) \
    NVN_PROC(void, MemoryPoolSetDebugLabel, (NvnMemoryPoolObject* pPool, const char* pLabel), pPool, pLabel) \
    NVN_PROC(uint32_t, MemoryPoolMapVirtual, (NvnMemoryPoolObject* pPool, int32_t count, const void* pRequests), pPool, count, pRequests) \
    NVN_PROC(void, BufferInvalidateMappedRange, (const NvnBufferObject* pBuffer, int64_t offset, uint64_t size), pBuffer, offset, size) \
    NVN_PROC(uint64_t, DeviceGetTimestampInNanoseconds, (const NvnDeviceObject* pDevice, const void* pCounterData), pDevice, pCounterData) \
    NVN_PROC(void, TextureBuilderSetSize2D, (NvnTextureBuilderObject* pBuilder, int32_t width, int32_t height), pBuilder, width, height)

