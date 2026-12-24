#pragma once

#include <stdint.h>

#include "nvn/nvn_Object.h"

// The NVN entry points the translated code calls (objects, memory, submission: a command goes to the renderer,
// nn/gfx/gfx_CommandBuffer.h), one line each: NVN_PROC(result, name after "nvn", parameters, arguments).
// The game's executable makes a function for each line (games/oot/patches/frame_spine.c) that calls the renderer's function
// of that name. Read as C and as C++

#define NVN_PROC_LIST(NVN_PROC) \
    NVN_PROC(uint32_t, CommandBufferInitialize, (NvnCommandBufferObject* pCmd, NvnDeviceObject* pDevice), pCmd, pDevice) \
    NVN_PROC(void, CommandBufferFinalize, (NvnCommandBufferObject* pCmd), pCmd) \
    NVN_PROC(void, CommandBufferAddControlMemory, (NvnCommandBufferObject* pCmd, void* pMemory, uint64_t size), pCmd, pMemory, size) \
    NVN_PROC(void, CommandBufferAddCommandMemory, (NvnCommandBufferObject* pCmd, NvnMemoryPoolObject* pPool, uint64_t offset, uint64_t size), pCmd, pPool, offset, size) \
    NVN_PROC(void, CommandBufferBeginRecording, (NvnCommandBufferObject* pCmd, const struct gpu_list_info* pListInfo), pCmd, pListInfo) \
    NVN_PROC(uint64_t, CommandBufferEndRecording, (NvnCommandBufferObject* pCmd), pCmd) \
    NVN_PROC(uint64_t, CommandBufferGetControlMemoryUsed, (NvnCommandBufferObject* pCmd), pCmd) \
    NVN_PROC(uint64_t, CommandBufferGetCommandMemoryUsed, (NvnCommandBufferObject* pCmd), pCmd) \
    NVN_PROC(void, CommandBufferSetMemoryCallback, (NvnCommandBufferObject* pCmd, const void* pCallback), pCmd, pCallback) \
    NVN_PROC(void, CommandBufferSetMemoryCallbackData, (NvnCommandBufferObject* pCmd, void* pData), pCmd, pData) \
    NVN_PROC(void, CommandBufferSetCommandMemoryCallbackEnabled, (NvnCommandBufferObject* pCmd, uint32_t enable), pCmd, enable) \
    NVN_PROC(uint64_t, DeviceGetTextureHandle, (const NvnDeviceObject* pDevice, int32_t texture, int32_t sampler), pDevice, texture, sampler) \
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
    NVN_PROC(void, BlendStateSetDefaults, (NvnBlendStateObject* pState), pState) \
    NVN_PROC(void, BlendStateSetBlendTarget, (NvnBlendStateObject* pState, int32_t target), pState, target) \
    NVN_PROC(void, BlendStateSetBlendFunc, (NvnBlendStateObject* pState, uint32_t srcColor, uint32_t dstColor, uint32_t srcAlpha, uint32_t dstAlpha), pState, srcColor, dstColor, srcAlpha, dstAlpha) \
    NVN_PROC(void, BlendStateSetBlendEquation, (NvnBlendStateObject* pState, uint32_t color, uint32_t alpha), pState, color, alpha) \
    NVN_PROC(void, ColorStateSetDefaults, (NvnColorStateObject* pState), pState) \
    NVN_PROC(void, ColorStateSetBlendEnable, (NvnColorStateObject* pState, int32_t target, uint32_t enable), pState, target, enable) \
    NVN_PROC(void, ColorStateSetLogicOp, (NvnColorStateObject* pState, uint32_t op), pState, op) \
    NVN_PROC(void, ChannelMaskStateSetChannelMask, (NvnChannelMaskStateObject* pState, int32_t target, uint32_t r, uint32_t g, uint32_t b, uint32_t a), pState, target, r, g, b, a) \
    NVN_PROC(void, DepthStencilStateSetDepthTestEnable, (NvnDepthStencilStateObject* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, DepthStencilStateSetDepthWriteEnable, (NvnDepthStencilStateObject* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, DepthStencilStateSetDepthFunc, (NvnDepthStencilStateObject* pState, uint32_t func), pState, func) \
    NVN_PROC(void, DepthStencilStateSetStencilTestEnable, (NvnDepthStencilStateObject* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, DepthStencilStateSetStencilFunc, (NvnDepthStencilStateObject* pState, uint32_t faces, uint32_t func), pState, faces, func) \
    NVN_PROC(void, DepthStencilStateSetStencilOp, (NvnDepthStencilStateObject* pState, uint32_t faces, uint32_t fail, uint32_t depthFail, uint32_t depthPass), pState, faces, fail, depthFail, depthPass) \
    NVN_PROC(void, PolygonStateSetCullFace, (NvnPolygonStateObject* pState, uint32_t face), pState, face) \
    NVN_PROC(void, PolygonStateSetFrontFace, (NvnPolygonStateObject* pState, uint32_t face), pState, face) \
    NVN_PROC(void, PolygonStateSetPolygonMode, (NvnPolygonStateObject* pState, uint32_t mode), pState, mode) \
    NVN_PROC(void, PolygonStateSetPolygonOffsetEnables, (NvnPolygonStateObject* pState, uint32_t enables), pState, enables) \
    NVN_PROC(void, DepthStencilStateSetDefaults, (NvnDepthStencilStateObject* pState), pState) \
    NVN_PROC(void, ChannelMaskStateSetDefaults, (NvnChannelMaskStateObject* pState), pState) \
    NVN_PROC(void, PolygonStateSetDefaults, (NvnPolygonStateObject* pState), pState) \
    NVN_PROC(void, MultisampleStateSetDefaults, (NvnMultisampleStateObject* pState), pState) \
    NVN_PROC(void, MultisampleStateSetMultisampleEnable, (NvnMultisampleStateObject* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, MultisampleStateSetSamples, (NvnMultisampleStateObject* pState, int32_t samples), pState, samples) \
    NVN_PROC(void, MultisampleStateSetAlphaToCoverageEnable, (NvnMultisampleStateObject* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, VertexStreamStateSetDefaults, (NvnVertexStreamStateObject* pState), pState) \
    NVN_PROC(void, VertexStreamStateSetStride, (NvnVertexStreamStateObject* pState, int64_t stride), pState, stride) \
    NVN_PROC(void, VertexStreamStateSetDivisor, (NvnVertexStreamStateObject* pState, int32_t divisor), pState, divisor) \
    NVN_PROC(void, VertexAttribStateSetDefaults, (NvnVertexAttribStateObject* pState), pState) \
    NVN_PROC(void, VertexAttribStateSetFormat, (NvnVertexAttribStateObject* pState, uint32_t format, int64_t offset), pState, format, offset) \
    NVN_PROC(void, VertexAttribStateSetStreamIndex, (NvnVertexAttribStateObject* pState, int32_t index), pState, index) \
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
    NVN_PROC(void, TexturePoolRegisterTexture, (NvnTexturePoolObject* pPool, int32_t id, const NvnTextureObject* pTexture, const NvnTextureViewObject* pView), pPool, id, pTexture, pView) \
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
    NVN_PROC(uint64_t, DeviceGetImageHandle, (const NvnDeviceObject* pDevice, int32_t texture), pDevice, texture) \
    NVN_PROC(void, TextureViewSetTarget, (NvnTextureViewObject* pView, uint32_t target), pView, target) \
    NVN_PROC(void, TextureViewSetSwizzle, (NvnTextureViewObject* pView, uint32_t r, uint32_t g, uint32_t b, uint32_t a), pView, r, g, b, a) \
    NVN_PROC(void, SamplerBuilderSetDevice, (NvnSamplerBuilderObject* pBuilder, NvnDeviceObject* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, SamplerBuilderSetDefaults, (NvnSamplerBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, SamplerBuilderSetMinMagFilter, (NvnSamplerBuilderObject* pBuilder, uint32_t min, uint32_t mag), pBuilder, min, mag) \
    NVN_PROC(void, SamplerBuilderSetWrapMode, (NvnSamplerBuilderObject* pBuilder, uint32_t s, uint32_t t, uint32_t r), pBuilder, s, t, r) \
    NVN_PROC(void, SamplerBuilderSetCompare, (NvnSamplerBuilderObject* pBuilder, uint32_t mode, uint32_t func), pBuilder, mode, func) \
    NVN_PROC(void, SamplerBuilderSetBorderColor, (NvnSamplerBuilderObject* pBuilder, const float* pColor), pBuilder, pColor) \
    NVN_PROC(void, SamplerBuilderSetReductionFilter, (NvnSamplerBuilderObject* pBuilder, uint32_t filter), pBuilder, filter) \
    NVN_PROC(uint32_t, SamplerInitialize, (NvnSamplerObject* pSampler, const NvnSamplerBuilderObject* pBuilder), pSampler, pBuilder) \
    NVN_PROC(void, SamplerFinalize, (NvnSamplerObject* pSampler), pSampler) \
    NVN_PROC(void, SamplerPoolRegisterSampler, (NvnSamplerPoolObject* pPool, int32_t id, const NvnSamplerObject* pSampler), pPool, id, pSampler) \
    NVN_PROC(void, SamplerGetMinMagFilter, (const NvnSamplerObject* pSampler, uint32_t* pMin, uint32_t* pMag), pSampler, pMin, pMag) \
    NVN_PROC(void, SamplerGetWrapMode, (const NvnSamplerObject* pSampler, uint32_t* pS, uint32_t* pT, uint32_t* pR), pSampler, pS, pT, pR) \
    NVN_PROC(void, SamplerGetLodClamp, (const NvnSamplerObject* pSampler, float* pMin, float* pMax), pSampler, pMin, pMax) \
    NVN_PROC(void, SamplerGetCompare, (const NvnSamplerObject* pSampler, uint32_t* pMode, uint32_t* pFunc), pSampler, pMode, pFunc) \
    NVN_PROC(void, SamplerGetBorderColor, (const NvnSamplerObject* pSampler, float* pColor), pSampler, pColor) \
    NVN_PROC(uint32_t, SamplerGetReductionFilter, (const NvnSamplerObject* pSampler), pSampler) \
    NVN_PROC(uint32_t, SamplerPoolInitialize, (NvnSamplerPoolObject* pPool, NvnMemoryPoolObject* pMemoryPool, int64_t offset, int32_t count), pPool, pMemoryPool, offset, count) \
    NVN_PROC(uint32_t, TexturePoolInitialize, (NvnTexturePoolObject* pPool, NvnMemoryPoolObject* pMemoryPool, int64_t offset, int32_t count), pPool, pMemoryPool, offset, count) \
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
    NVN_PROC(void, QueueSubmitCommands, (NvnQueueObject* pQueue, int32_t count, const uint64_t* pHandles), pQueue, count, pHandles) \
    NVN_PROC(void, QueueFlush, (NvnQueueObject* pQueue), pQueue) \
    NVN_PROC(void, QueueFinish, (NvnQueueObject* pQueue), pQueue) \
    NVN_PROC(void, QueueFenceSync, (NvnQueueObject* pQueue, NvnSyncObject* pSync, uint32_t condition, uint32_t flags), pQueue, pSync, condition, flags) \
    NVN_PROC(void, QueueWaitSync, (NvnQueueObject* pQueue, const NvnSyncObject* pSync), pQueue, pSync) \
    NVN_PROC(void, QueuePresentTexture, (NvnQueueObject* pQueue, NvnWindowObject* pWindow, int32_t textureIndex), pQueue, pWindow, textureIndex) \
    NVN_PROC(uint32_t, SyncInitialize, (NvnSyncObject* pSync, NvnDeviceObject* pDevice), pSync, pDevice) \
    NVN_PROC(void, SyncFinalize, (NvnSyncObject* pSync), pSync) \
    NVN_PROC(void, QueueBuilderSetDevice, (NvnQueueBuilderObject* pBuilder, NvnDeviceObject* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, QueueBuilderSetDefaults, (NvnQueueBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, QueueBuilderSetFlags, (NvnQueueBuilderObject* pBuilder, int32_t flags), pBuilder, flags) \
    NVN_PROC(void, QueueBuilderSetCommandMemorySize, (NvnQueueBuilderObject* pBuilder, int64_t size), pBuilder, size) \
    NVN_PROC(void, QueueBuilderSetComputeMemorySize, (NvnQueueBuilderObject* pBuilder, int64_t size), pBuilder, size) \
    NVN_PROC(void, QueueBuilderSetControlMemorySize, (NvnQueueBuilderObject* pBuilder, int64_t size), pBuilder, size) \
    NVN_PROC(int64_t, QueueBuilderGetQueueMemorySize, (const NvnQueueBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, QueueBuilderSetQueueMemory, (NvnQueueBuilderObject* pBuilder, uint8_t* pMemory, int64_t size), pBuilder, pMemory, size) \
    NVN_PROC(void, QueueBuilderSetPrimaryQueue, (NvnQueueBuilderObject* pBuilder, NvnQueueObject* pQueue), pBuilder, pQueue) \
    NVN_PROC(uint32_t, QueueInitialize, (NvnQueueObject* pQueue, const NvnQueueBuilderObject* pBuilder), pQueue, pBuilder) \
    NVN_PROC(void, QueueFinalize, (NvnQueueObject* pQueue), pQueue) \
    NVN_PROC(void, EventBuilderSetDefaults, (NvnEventBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, EventBuilderSetStorage, (NvnEventBuilderObject* pBuilder, const NvnMemoryPoolObject* pPool, int64_t offset), pBuilder, pPool, offset) \
    NVN_PROC(uint32_t, EventInitialize, (NvnEventObject* pEvent, const NvnEventBuilderObject* pBuilder), pEvent, pBuilder) \
    NVN_PROC(void, EventFinalize, (NvnEventObject* pEvent), pEvent) \
    NVN_PROC(uint32_t, SyncWait, (const NvnSyncObject* pSync, uint64_t timeout), pSync, timeout) \
    NVN_PROC(void, EventSignal, (NvnEventObject* pEvent, uint32_t mode, uint32_t value), pEvent, mode, value) \
    NVN_PROC(uint32_t, EventGetValue, (const NvnEventObject* pEvent), pEvent) \
    NVN_PROC(uint64_t, DeviceGetTimestampInNanoseconds, (const NvnDeviceObject* pDevice, const void* pCounterData), pDevice, pCounterData) \
    NVN_PROC(void, TextureBuilderSetSize2D, (NvnTextureBuilderObject* pBuilder, int32_t width, int32_t height), pBuilder, width, height) \
    NVN_PROC(void, WindowBuilderSetDefaults, (NvnWindowBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, WindowBuilderSetDevice, (NvnWindowBuilderObject* pBuilder, NvnDeviceObject* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, WindowBuilderSetNativeWindow, (NvnWindowBuilderObject* pBuilder, void* pNativeWindow), pBuilder, pNativeWindow) \
    NVN_PROC(void, WindowBuilderSetTextures, (NvnWindowBuilderObject* pBuilder, int32_t numTextures, NvnTextureObject* const* ppTextures), pBuilder, numTextures, ppTextures) \
    NVN_PROC(void, WindowBuilderSetNumActiveTextures, (NvnWindowBuilderObject* pBuilder, int32_t numActiveTextures), pBuilder, numActiveTextures) \
    NVN_PROC(void, WindowBuilderSetPresentInterval, (NvnWindowBuilderObject* pBuilder, int32_t presentInterval), pBuilder, presentInterval) \
    NVN_PROC(uint32_t, WindowInitialize, (NvnWindowObject* pWindow, const NvnWindowBuilderObject* pBuilder), pWindow, pBuilder) \
    NVN_PROC(void, WindowFinalize, (NvnWindowObject* pWindow), pWindow) \
    NVN_PROC(uint32_t, WindowAcquireTexture, (NvnWindowObject* pWindow, NvnSyncObject* pSync, int32_t* pTextureIndex), pWindow, pSync, pTextureIndex) \
    NVN_PROC(void, WindowSetCrop, (NvnWindowObject* pWindow, int32_t x, int32_t y, int32_t width, int32_t height), pWindow, x, y, width, height) \
    NVN_PROC(void, WindowSetNumActiveTextures, (NvnWindowObject* pWindow, int32_t numActiveTextures), pWindow, numActiveTextures) \
    NVN_PROC(void, WindowSetPresentInterval, (NvnWindowObject* pWindow, int32_t presentInterval), pWindow, presentInterval)

// The same with floats: NVN_PROC(name after "nvn", parameters, object, floats)
#define NVN_FLOAT_PROC_LIST(NVN_PROC) \
    NVN_PROC(SamplerBuilderSetLodClamp, (NvnSamplerBuilderObject* pBuilder, float min, float max), pBuilder, min, max) \
    NVN_PROC(SamplerBuilderSetLodBias, (NvnSamplerBuilderObject* pBuilder, float bias), pBuilder, bias) \
    NVN_PROC(SamplerBuilderSetMaxAnisotropy, (NvnSamplerBuilderObject* pBuilder, float max), pBuilder, max)

// The getters whose result is a float: NVN_PROC(name after "nvn", parameters, arguments)
#define NVN_FLOAT_RESULT_PROC_LIST(NVN_PROC) \
    NVN_PROC(SamplerGetLodBias, (const NvnSamplerObject* pSampler), pSampler) \
    NVN_PROC(SamplerGetMaxAnisotropy, (const NvnSamplerObject* pSampler), pSampler)
