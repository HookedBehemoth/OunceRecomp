#pragma once

#include <stdint.h>

#include "nvn/nvn_Object.h"

// The NVN entry points the translated code calls, one line each: NVN_PROC(result, name after "nvn", parameters, arguments).
// The game's executable makes a function for each line (games/oot/patches/frame_spine.c) that calls the renderer's function
// of that name. Read as C and as C++

#define NVN_PROC_LIST(NVN_PROC) \
    NVN_PROC(uint32_t, CommandBufferInitialize, (void* pCmd, void* pDevice), pCmd, pDevice) \
    NVN_PROC(void, CommandBufferFinalize, (void* pCmd), pCmd) \
    NVN_PROC(void, CommandBufferAddControlMemory, (void* pCmd, void* pMemory, uint64_t size), pCmd, pMemory, size) \
    NVN_PROC(void, CommandBufferAddCommandMemory, (void* pCmd, void* pPool, uint64_t offset, uint64_t size), pCmd, pPool, offset, size) \
    NVN_PROC(void, CommandBufferBeginRecording, (void* pCmd), pCmd) \
    NVN_PROC(uint64_t, CommandBufferEndRecording, (void* pCmd), pCmd) \
    NVN_PROC(uint64_t, CommandBufferGetControlMemoryUsed, (void* pCmd), pCmd) \
    NVN_PROC(uint64_t, CommandBufferGetCommandMemoryUsed, (void* pCmd), pCmd) \
    NVN_PROC(void, CommandBufferSetMemoryCallback, (void* pCmd, const void* pCallback), pCmd, pCallback) \
    NVN_PROC(void, CommandBufferSetMemoryCallbackData, (void* pCmd, void* pData), pCmd, pData) \
    NVN_PROC(void, CommandBufferSetCommandMemoryCallbackEnabled, (void* pCmd, uint32_t enable), pCmd, enable) \
    NVN_PROC(void, CommandBufferSetRecordingMode, (void* pCmd, uint32_t mode), pCmd, mode) \
    NVN_PROC(void, CommandBufferSetComputeOverlapMode, (void* pCmd, uint32_t mode), pCmd, mode) \
    NVN_PROC(void, CommandBufferReportCounter, (void* pCmd, uint32_t type, uint64_t address), pCmd, type, address) \
    NVN_PROC(void, CommandBufferCallCommands, (void* pCmd, int32_t count, const uint64_t* pHandles), pCmd, count, pHandles) \
    NVN_PROC(void, CommandBufferBindProgram, (void* pCmd, const void* pProgram, uint32_t stages), pCmd, pProgram, stages) \
    NVN_PROC(void, CommandBufferBindUniformBuffer, (void* pCmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size), pCmd, stage, slot, address, size) \
    NVN_PROC(void, CommandBufferBindStorageBuffer, (void* pCmd, uint32_t stage, int32_t slot, uint64_t address, uint64_t size), pCmd, stage, slot, address, size) \
    NVN_PROC(void, CommandBufferBindTexture, (void* pCmd, uint32_t stage, int32_t slot, uint64_t handle), pCmd, stage, slot, handle) \
    NVN_PROC(void, CommandBufferBindTexturesDeferred, (void* pCmd, uint32_t stage, int32_t first, int32_t count, const uint64_t* pHandles), pCmd, stage, first, count, pHandles) \
    NVN_PROC(void, CommandBufferSetPrimitiveRestart, (void* pCmd, uint32_t enable, uint32_t index), pCmd, enable, index) \
    NVN_PROC(void, CommandBufferDrawElementsIndirect, (void* pCmd, uint32_t primitive, uint32_t type, uint64_t indices, uint64_t arguments), pCmd, primitive, type, indices, arguments) \
    NVN_PROC(uint64_t, DeviceGetTextureHandle, (const void* pDevice, int32_t texture, int32_t sampler), pDevice, texture, sampler) \
    NVN_PROC(void, CommandBufferSetScissor, (void* pCmd, int32_t x, int32_t y, uint32_t width, uint32_t height), pCmd, x, y, width, height) \
    NVN_PROC(void, CommandBufferSetViewport, (void* pCmd, int32_t x, int32_t y, uint32_t width, uint32_t height), pCmd, x, y, width, height) \
    NVN_PROC(void, CommandBufferBarrier, (void* pCmd, uint32_t bits), pCmd, bits) \
    NVN_PROC(void, CommandBufferSignalEvent, (void* pCmd, void* pEvent, uint32_t mode, uint32_t stages, uint32_t flags, uint32_t value), pCmd, pEvent, mode, stages, flags, value) \
    NVN_PROC(void, CommandBufferWaitEvent, (void* pCmd, void* pEvent, uint32_t mode, uint32_t value), pCmd, pEvent, mode, value) \
    NVN_PROC(void, CommandBufferBindShadingRateImage, (void* pCmd, const void* pTexture, uint32_t unk), pCmd, pTexture, unk) \
    NVN_PROC(void, CommandBufferShadingRateImagePalette, (void* pCmd, uint32_t viewport, uint32_t count, const void* pRates), pCmd, viewport, count, pRates) \
    NVN_PROC(void*, BufferMap, (const void* pBuffer), pBuffer) \
    NVN_PROC(void, BufferFlushMappedRange, (const void* pBuffer, int64_t offset, uint64_t size), pBuffer, offset, size) \
    NVN_PROC(void, BufferBuilderSetDevice, (void* pBuilder, void* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, BufferBuilderSetDefaults, (void* pBuilder), pBuilder) \
    NVN_PROC(void, BufferBuilderSetStorage, (void* pBuilder, void* pPool, int64_t offset, uint64_t size), pBuilder, pPool, offset, size) \
    NVN_PROC(uint32_t, BufferInitialize, (void* pBuffer, const void* pBuilder), pBuffer, pBuilder) \
    NVN_PROC(void, BufferFinalize, (void* pBuffer), pBuffer) \
    NVN_PROC(uint64_t, TextureBuilderGetZCullStorageSize, (const void* pBuilder), pBuilder) \
    NVN_PROC(int32_t, TextureBuilderGetStorageClass, (const NvnTextureBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(uint64_t, BufferGetAddress, (const void* pBuffer), pBuffer) \
    NVN_PROC(void, CommandBufferBindVertexBuffer, (void* pCmd, int32_t binding, uint64_t address, uint64_t size), pCmd, binding, address, size) \
    NVN_PROC(void, CommandBufferBindVertexAttribState, (void* pCmd, int32_t count, const void* pStates), pCmd, count, pStates) \
    NVN_PROC(void, CommandBufferBindVertexStreamState, (void* pCmd, int32_t count, const void* pStates), pCmd, count, pStates) \
    NVN_PROC(void, CommandBufferUpdateUniformBuffer, (void* pCmd, uint64_t address, uint64_t size, int64_t offset, uint64_t dataSize, const void* pData), pCmd, address, size, offset, dataSize, pData) \
    NVN_PROC(void, CommandBufferDrawArrays, (void* pCmd, uint32_t primitive, int32_t first, int32_t count), pCmd, primitive, first, count) \
    NVN_PROC(void, CommandBufferDrawArraysInstanced, (void* pCmd, uint32_t primitive, int32_t first, int32_t count, int32_t baseInstance, int32_t instances), pCmd, primitive, first, count, baseInstance, instances) \
    NVN_PROC(void, CommandBufferDrawElements, (void* pCmd, uint32_t primitive, uint32_t type, int32_t count, uint64_t address), pCmd, primitive, type, count, address) \
    NVN_PROC(void, CommandBufferDrawElementsBaseVertex, (void* pCmd, uint32_t primitive, uint32_t type, int32_t count, uint64_t address, int32_t baseVertex), pCmd, primitive, type, count, address, baseVertex) \
    NVN_PROC(void, CommandBufferDrawElementsInstanced, (void* pCmd, uint32_t primitive, uint32_t type, int32_t count, uint64_t address, int32_t baseVertex, int32_t baseInstance, int32_t instances), pCmd, primitive, type, count, address, baseVertex, baseInstance, instances) \
    NVN_PROC(void, BlendStateSetDefaults, (void* pState), pState) \
    NVN_PROC(void, BlendStateSetBlendTarget, (void* pState, int32_t target), pState, target) \
    NVN_PROC(void, BlendStateSetBlendFunc, (void* pState, uint32_t srcColor, uint32_t dstColor, uint32_t srcAlpha, uint32_t dstAlpha), pState, srcColor, dstColor, srcAlpha, dstAlpha) \
    NVN_PROC(void, BlendStateSetBlendEquation, (void* pState, uint32_t color, uint32_t alpha), pState, color, alpha) \
    NVN_PROC(void, ColorStateSetDefaults, (void* pState), pState) \
    NVN_PROC(void, ColorStateSetBlendEnable, (void* pState, int32_t target, uint32_t enable), pState, target, enable) \
    NVN_PROC(void, ColorStateSetLogicOp, (void* pState, uint32_t op), pState, op) \
    NVN_PROC(void, ChannelMaskStateSetChannelMask, (void* pState, int32_t target, uint32_t r, uint32_t g, uint32_t b, uint32_t a), pState, target, r, g, b, a) \
    NVN_PROC(void, DepthStencilStateSetDepthTestEnable, (void* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, DepthStencilStateSetDepthWriteEnable, (void* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, DepthStencilStateSetDepthFunc, (void* pState, uint32_t func), pState, func) \
    NVN_PROC(void, DepthStencilStateSetStencilTestEnable, (void* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, DepthStencilStateSetStencilFunc, (void* pState, uint32_t faces, uint32_t func), pState, faces, func) \
    NVN_PROC(void, DepthStencilStateSetStencilOp, (void* pState, uint32_t faces, uint32_t fail, uint32_t depthFail, uint32_t depthPass), pState, faces, fail, depthFail, depthPass) \
    NVN_PROC(void, PolygonStateSetCullFace, (void* pState, uint32_t face), pState, face) \
    NVN_PROC(void, PolygonStateSetFrontFace, (void* pState, uint32_t face), pState, face) \
    NVN_PROC(void, PolygonStateSetPolygonMode, (void* pState, uint32_t mode), pState, mode) \
    NVN_PROC(void, PolygonStateSetPolygonOffsetEnables, (void* pState, uint32_t enables), pState, enables) \
    NVN_PROC(void, DepthStencilStateSetDefaults, (void* pState), pState) \
    NVN_PROC(void, ChannelMaskStateSetDefaults, (void* pState), pState) \
    NVN_PROC(void, PolygonStateSetDefaults, (void* pState), pState) \
    NVN_PROC(void, MultisampleStateSetDefaults, (void* pState), pState) \
    NVN_PROC(void, MultisampleStateSetMultisampleEnable, (void* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, MultisampleStateSetSamples, (void* pState, int32_t samples), pState, samples) \
    NVN_PROC(void, MultisampleStateSetAlphaToCoverageEnable, (void* pState, uint32_t enable), pState, enable) \
    NVN_PROC(void, VertexStreamStateSetDefaults, (void* pState), pState) \
    NVN_PROC(void, VertexStreamStateSetStride, (void* pState, int64_t stride), pState, stride) \
    NVN_PROC(void, VertexStreamStateSetDivisor, (void* pState, int32_t divisor), pState, divisor) \
    NVN_PROC(void, VertexAttribStateSetDefaults, (void* pState), pState) \
    NVN_PROC(void, VertexAttribStateSetFormat, (void* pState, uint32_t format, int64_t offset), pState, format, offset) \
    NVN_PROC(void, VertexAttribStateSetStreamIndex, (void* pState, int32_t index), pState, index) \
    NVN_PROC(void, CommandBufferBindBlendState, (void* pCmd, const void* pState), pCmd, pState) \
    NVN_PROC(void, CommandBufferBindColorState, (void* pCmd, const void* pState), pCmd, pState) \
    NVN_PROC(void, CommandBufferSetBlendColor, (void* pCmd, const float* pColor), pCmd, pColor) \
    NVN_PROC(void, CommandBufferBindChannelMaskState, (void* pCmd, const void* pState), pCmd, pState) \
    NVN_PROC(void, CommandBufferBindDepthStencilState, (void* pCmd, const void* pState), pCmd, pState) \
    NVN_PROC(void, CommandBufferSetStencilValueMask, (void* pCmd, uint32_t faces, uint32_t mask), pCmd, faces, mask) \
    NVN_PROC(void, CommandBufferSetStencilMask, (void* pCmd, uint32_t faces, uint32_t mask), pCmd, faces, mask) \
    NVN_PROC(void, CommandBufferSetStencilRef, (void* pCmd, uint32_t faces, int32_t ref), pCmd, faces, ref) \
    NVN_PROC(void, CommandBufferBindPolygonState, (void* pCmd, const void* pState), pCmd, pState) \
    NVN_PROC(void, TextureBuilderSetDevice, (void* pBuilder, void* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, TextureBuilderSetDefaults, (void* pBuilder), pBuilder) \
    NVN_PROC(void, TextureBuilderSetTarget, (void* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetWidth, (void* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetHeight, (void* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetDepth, (void* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetLevels, (void* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetFormat, (void* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetSamples, (void* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetDepthStencilMode, (void* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetFlags, (void* pBuilder, uint32_t value), pBuilder, value) \
    NVN_PROC(void, TextureBuilderSetStride, (void* pBuilder, int64_t stride), pBuilder, stride) \
    NVN_PROC(void, TextureBuilderSetSwizzle, (void* pBuilder, uint32_t r, uint32_t g, uint32_t b, uint32_t a), pBuilder, r, g, b, a) \
    NVN_PROC(uint64_t, TextureBuilderGetStorageAlignment, (const void* pBuilder), pBuilder) \
    NVN_PROC(uint32_t, TextureBuilderGetFlags, (const void* pBuilder), pBuilder) \
    NVN_PROC(uint32_t, TextureGetFlags, (const void* pTexture), pTexture) \
    NVN_PROC(void, TextureFinalize, (void* pTexture), pTexture) \
    NVN_PROC(void, TexturePoolRegisterTexture, (void* pPool, int32_t id, const void* pTexture, const void* pView), pPool, id, pTexture, pView) \
    NVN_PROC(void, DeviceGetInteger, (const void* pDevice, uint32_t info, int32_t* pValue), pDevice, info, pValue) \
    NVN_PROC(void, DeviceBuilderSetDefaults, (NvnDeviceBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, DeviceBuilderSetFlags, (NvnDeviceBuilderObject* pBuilder, uint32_t flags), pBuilder, flags) \
    NVN_PROC(uint32_t, DeviceInitialize, (NvnDeviceObject* pDevice, const NvnDeviceBuilderObject* pBuilder), pDevice, pBuilder) \
    NVN_PROC(void, DeviceInstallDebugCallback, (NvnDeviceObject* pDevice, uint64_t callback, uint64_t userData, uint32_t enable), pDevice, callback, userData, enable) \
    NVN_PROC(void, InstallGlobalDebugCallback, (uint64_t callback, uint64_t userData), callback, userData) \
    NVN_PROC(void, DeviceSetWindowOriginMode, (void* pDevice, uint32_t mode), pDevice, mode) \
    NVN_PROC(void, DeviceSetDepthMode, (void* pDevice, uint32_t mode), pDevice, mode) \
    NVN_PROC(uint32_t, DeviceRegisterFastClearColor, (void* pDevice, const float* pColor, uint32_t format), pDevice, pColor, format) \
    NVN_PROC(void, CommandBufferClearTexture, (void* pCmd, const void* pTexture, const void* pView, const void* pRegion, const float* pColor, uint32_t mask), pCmd, pTexture, pView, pRegion, pColor, mask) \
    NVN_PROC(void, TextureBuilderSetStorage, (void* pBuilder, void* pPool, int64_t offset), pBuilder, pPool, offset) \
    NVN_PROC(uint64_t, TextureBuilderGetStorageSize, (const void* pBuilder), pBuilder) \
    NVN_PROC(void, TextureBuilderSetPackagedTextureLayout, (void* pBuilder, const void* pLayout), pBuilder, pLayout) \
    NVN_PROC(uint32_t, TextureInitialize, (void* pTexture, const void* pBuilder), pTexture, pBuilder) \
    NVN_PROC(void, MemoryPoolInvalidateMappedRange, (void* pPool, int64_t offset, uint64_t size), pPool, offset, size) \
    NVN_PROC(uint32_t, ProgramInitialize, (void* pProgram, void* pDevice), pProgram, pDevice) \
    NVN_PROC(void, ProgramFinalize, (void* pProgram), pProgram) \
    NVN_PROC(uint8_t, ProgramSetShaders, (void* pProgram, int32_t count, const void* pShaders), pProgram, count, pShaders) \
    NVN_PROC(uint8_t, ProgramSetShadersExt, (void* pProgram, int32_t count, const void* pShaders), pProgram, count, pShaders) \
    NVN_PROC(void, ProgramBuilderSetDefaults, (void* pBuilder), pBuilder) \
    NVN_PROC(void, ProgramBuilderSetDevice, (void* pBuilder, void* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, ProgramBuilderSetShaders, (void* pBuilder, int32_t count, const void* pShaders), pBuilder, count, pShaders) \
    NVN_PROC(uint8_t, ProgramInitializeFromBuilder, (void* pProgram, const void* pBuilder), pProgram, pBuilder) \
    NVN_PROC(uint64_t, DeviceGetImageHandle, (const void* pDevice, int32_t texture), pDevice, texture) \
    NVN_PROC(void, CommandBufferBindImage, (void* pCmd, uint32_t stage, int32_t slot, uint64_t handle), pCmd, stage, slot, handle) \
    NVN_PROC(void, TextureViewSetTarget, (void* pView, uint32_t target), pView, target) \
    NVN_PROC(void, TextureViewSetSwizzle, (void* pView, uint32_t r, uint32_t g, uint32_t b, uint32_t a), pView, r, g, b, a) \
    NVN_PROC(void, SamplerBuilderSetDevice, (void* pBuilder, void* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, SamplerBuilderSetDefaults, (void* pBuilder), pBuilder) \
    NVN_PROC(void, SamplerBuilderSetMinMagFilter, (void* pBuilder, uint32_t min, uint32_t mag), pBuilder, min, mag) \
    NVN_PROC(void, SamplerBuilderSetWrapMode, (void* pBuilder, uint32_t s, uint32_t t, uint32_t r), pBuilder, s, t, r) \
    NVN_PROC(void, SamplerBuilderSetCompare, (void* pBuilder, uint32_t mode, uint32_t func), pBuilder, mode, func) \
    NVN_PROC(void, SamplerBuilderSetBorderColor, (void* pBuilder, const float* pColor), pBuilder, pColor) \
    NVN_PROC(void, SamplerBuilderSetReductionFilter, (void* pBuilder, uint32_t filter), pBuilder, filter) \
    NVN_PROC(uint32_t, SamplerInitialize, (void* pSampler, const void* pBuilder), pSampler, pBuilder) \
    NVN_PROC(void, SamplerFinalize, (void* pSampler), pSampler) \
    NVN_PROC(void, SamplerPoolRegisterSampler, (void* pPool, int32_t id, const void* pSampler), pPool, id, pSampler) \
    NVN_PROC(void, SamplerGetMinMagFilter, (const void* pSampler, uint32_t* pMin, uint32_t* pMag), pSampler, pMin, pMag) \
    NVN_PROC(void, SamplerGetWrapMode, (const void* pSampler, uint32_t* pS, uint32_t* pT, uint32_t* pR), pSampler, pS, pT, pR) \
    NVN_PROC(void, SamplerGetLodClamp, (const void* pSampler, float* pMin, float* pMax), pSampler, pMin, pMax) \
    NVN_PROC(void, SamplerGetCompare, (const void* pSampler, uint32_t* pMode, uint32_t* pFunc), pSampler, pMode, pFunc) \
    NVN_PROC(void, SamplerGetBorderColor, (const void* pSampler, float* pColor), pSampler, pColor) \
    NVN_PROC(uint32_t, SamplerGetReductionFilter, (const void* pSampler), pSampler) \
    NVN_PROC(uint32_t, SamplerPoolInitialize, (void* pPool, void* pMemoryPool, int64_t offset, int32_t count), pPool, pMemoryPool, offset, count) \
    NVN_PROC(uint32_t, TexturePoolInitialize, (void* pPool, void* pMemoryPool, int64_t offset, int32_t count), pPool, pMemoryPool, offset, count) \
    NVN_PROC(void, TextureViewSetDefaults, (void* pView), pView) \
    NVN_PROC(void, TextureViewSetLevels, (void* pView, int32_t base, int32_t count), pView, base, count) \
    NVN_PROC(void, TextureViewSetLayers, (void* pView, int32_t first, int32_t count), pView, first, count) \
    NVN_PROC(void, CommandBufferSetRenderTargets, (void* pCmd, int32_t count, const void* const* ppTextures, const void* const* ppViews, const void* pDepthTexture, const void* pDepthView), pCmd, count, ppTextures, ppViews, pDepthTexture, pDepthView) \
    NVN_PROC(void, CommandBufferClearColor, (void* pCmd, int32_t index, const float* pColor, uint32_t mask), pCmd, index, pColor, mask) \
    NVN_PROC(void, CommandBufferClearBuffer, (void* pCmd, uint64_t address, uint64_t size, uint32_t value), pCmd, address, size, value) \
    NVN_PROC(void, CommandBufferReportValue, (void* pCmd, uint32_t value, uint64_t address), pCmd, value, address) \
    NVN_PROC(void, CommandBufferSetRenderEnable, (void* pCmd, uint32_t enable), pCmd, enable) \
    NVN_PROC(void, CommandBufferSetRenderEnableConditional, (void* pCmd, uint32_t mode, uint64_t address), pCmd, mode, address) \
    NVN_PROC(void, CommandBufferSetTiledCacheAction, (void* pCmd, uint32_t action), pCmd, action) \
    NVN_PROC(void, CommandBufferSetTiledCacheTileSize, (void* pCmd, uint32_t width, uint32_t height), pCmd, width, height) \
    NVN_PROC(void, CommandBufferSetDepthClamp, (void* pCmd, uint32_t enable), pCmd, enable) \
    NVN_PROC(void, CommandBufferResetCounter, (void* pCmd, uint32_t type), pCmd, type) \
    NVN_PROC(void, CommandBufferSetGeometryProcessingMode, (void* pCmd, uint32_t mode), pCmd, mode) \
    NVN_PROC(void, CommandBufferDrawMeshTasks, (void* pCmd, uint32_t first, uint32_t count), pCmd, first, count) \
    NVN_PROC(void, CommandBufferDrawMeshTasksIndirect, (void* pCmd, uint64_t arguments), pCmd, arguments) \
    NVN_PROC(void, CommandBufferSetConservativeRasterEnable, (void* pCmd, uint32_t enable), pCmd, enable) \
    NVN_PROC(void, CommandBufferSetConservativeRasterMode, (void* pCmd, uint32_t mode, uint32_t bits), pCmd, mode, bits) \
    NVN_PROC(void, CommandBufferBindImages, (void* pCmd, uint32_t stage, int32_t first, int32_t count, const uint64_t* pHandles), pCmd, stage, first, count, pHandles) \
    NVN_PROC(void, CommandBufferBindTextures, (void* pCmd, uint32_t stage, int32_t first, int32_t count, const uint64_t* pHandles), pCmd, stage, first, count, pHandles) \
    NVN_PROC(void, CommandBufferBindStorageBuffers, (void* pCmd, uint32_t stage, int32_t first, int32_t count, const void* pRanges), pCmd, stage, first, count, pRanges) \
    NVN_PROC(void, CommandBufferPushComputeConstants, (void* pCmd, uint32_t unk, int32_t offset, uint32_t size, const void* pData), pCmd, unk, offset, size, pData) \
    NVN_PROC(void, CommandBufferDispatchCompute, (void* pCmd, int32_t x, int32_t y, int32_t z), pCmd, x, y, z) \
    NVN_PROC(void, CommandBufferDispatchComputeIndirect, (void* pCmd, uint64_t address), pCmd, address) \
    NVN_PROC(void, CommandBufferCopyBufferToTexture, (void* pCmd, uint64_t fromAddress, const void* pTo, const void* pToView, const void* pToRegion, uint32_t flags), pCmd, fromAddress, pTo, pToView, pToRegion, flags) \
    NVN_PROC(void, CommandBufferCopyTextureToBuffer, (void* pCmd, const void* pFrom, const void* pFromView, const void* pFromRegion, uint64_t toAddress, uint32_t flags), pCmd, pFrom, pFromView, pFromRegion, toAddress, flags) \
    NVN_PROC(void, CommandBufferCopyTextureToTexture, (void* pCmd, const void* pFrom, const void* pFromView, const void* pFromRegion, const void* pTo, const void* pToView, const void* pToRegion, uint32_t flags), pCmd, pFrom, pFromView, pFromRegion, pTo, pToView, pToRegion, flags) \
    NVN_PROC(void, CommandBufferSetViewports, (void* pCmd, int32_t first, int32_t count, const float* pRects), pCmd, first, count, pRects) \
    NVN_PROC(void, CommandBufferSetDepthRanges, (void* pCmd, int32_t first, int32_t count, const float* pRanges), pCmd, first, count, pRanges) \
    NVN_PROC(void, CommandBufferSetScissors, (void* pCmd, int32_t first, int32_t count, const int32_t* pRects), pCmd, first, count, pRects) \
    NVN_PROC(void, CommandBufferBindMultisampleState, (void* pCmd, const void* pState), pCmd, pState) \
    NVN_PROC(void, CommandBufferSetSampleMask, (void* pCmd, uint32_t mask), pCmd, mask) \
    NVN_PROC(void, CommandBufferSetRasterizerDiscard, (void* pCmd, uint32_t enable), pCmd, enable) \
    NVN_PROC(void, CommandBufferSetShadingRatePaletteMode, (void* pCmd, uint32_t mode), pCmd, mode) \
    NVN_PROC(uint32_t, TextureGetTarget, (const void* pTexture), pTexture) \
    NVN_PROC(int32_t, TextureGetDepth, (const void* pTexture), pTexture) \
    NVN_PROC(uint8_t, TextureViewGetLevels, (const void* pView, int32_t* pBase, int32_t* pCount), pView, pBase, pCount) \
    NVN_PROC(uint8_t, TextureViewGetLayers, (const void* pView, int32_t* pFirst, int32_t* pCount), pView, pFirst, pCount) \
    NVN_PROC(uint8_t, TextureViewGetTarget, (const void* pView, uint32_t* pTarget), pView, pTarget) \
    NVN_PROC(int32_t, TextureGetWidth, (const void* pTexture), pTexture) \
    NVN_PROC(int32_t, TextureGetHeight, (const void* pTexture), pTexture) \
    NVN_PROC(uint32_t, TextureGetFormat, (const void* pTexture), pTexture) \
    NVN_PROC(uint64_t, TextureGetTextureAddress, (const void* pTexture), pTexture) \
    NVN_PROC(void, TextureViewSetDepthStencilMode, (void* pView, uint32_t mode), pView, mode) \
    NVN_PROC(void, TextureWriteTexels, (const void* pTexture, const void* pView, const void* pRegion, const void* pTexels), pTexture, pView, pRegion, pTexels) \
    NVN_PROC(void, TextureReadTexels, (const void* pTexture, const void* pView, const void* pRegion, void* pTexels), pTexture, pView, pRegion, pTexels) \
    NVN_PROC(void, TextureFlushTexels, (const void* pTexture, const void* pView, const void* pRegion), pTexture, pView, pRegion) \
    NVN_PROC(void, TextureInvalidateTexels, (const void* pTexture, const void* pView, const void* pRegion), pTexture, pView, pRegion) \
    NVN_PROC(void, TextureViewSetFormat, (void* pView, uint32_t format), pView, format) \
    NVN_PROC(void, MemoryPoolBuilderSetDefaults, (void* pBuilder), pBuilder) \
    NVN_PROC(void, MemoryPoolBuilderSetDevice, (void* pBuilder, void* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, MemoryPoolBuilderSetFlags, (void* pBuilder, uint32_t flags), pBuilder, flags) \
    NVN_PROC(void, MemoryPoolBuilderSetStorage, (void* pBuilder, void* pMemory, uint64_t size), pBuilder, pMemory, size) \
    NVN_PROC(uint32_t, MemoryPoolInitialize, (void* pPool, const void* pBuilder), pPool, pBuilder) \
    NVN_PROC(void, MemoryPoolFinalize, (void* pPool), pPool) \
    NVN_PROC(uint32_t, MemoryPoolGetFlags, (void* pPool), pPool) \
    NVN_PROC(void*, MemoryPoolMap, (const void* pPool), pPool) \
    NVN_PROC(uint64_t, MemoryPoolGetBufferAddress, (const void* pPool), pPool) \
    NVN_PROC(uint64_t, MemoryPoolGetSize, (const void* pPool), pPool) \
    NVN_PROC(void, MemoryPoolFlushMappedRange, (void* pPool, int64_t offset, uint64_t size), pPool, offset, size) \
    NVN_PROC(void, MemoryPoolSetDebugLabel, (void* pPool, const char* pLabel), pPool, pLabel) \
    NVN_PROC(uint32_t, MemoryPoolMapVirtual, (void* pPool, int32_t count, const void* pRequests), pPool, count, pRequests) \
    NVN_PROC(void, BufferInvalidateMappedRange, (const void* pBuffer, int64_t offset, uint64_t size), pBuffer, offset, size) \
    NVN_PROC(void, QueueSubmitCommands, (void* pQueue, int32_t count, const uint64_t* pHandles), pQueue, count, pHandles) \
    NVN_PROC(void, QueueFlush, (void* pQueue), pQueue) \
    NVN_PROC(void, QueueFinish, (void* pQueue), pQueue) \
    NVN_PROC(void, QueueFenceSync, (void* pQueue, void* pSync, uint32_t condition, uint32_t flags), pQueue, pSync, condition, flags) \
    NVN_PROC(void, QueueWaitSync, (void* pQueue, const void* pSync), pQueue, pSync) \
    NVN_PROC(void, QueuePresentTexture, (void* pQueue, void* pWindow, int32_t textureIndex), pQueue, pWindow, textureIndex) \
    NVN_PROC(uint32_t, SyncInitialize, (void* pSync, void* pDevice), pSync, pDevice) \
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
    NVN_PROC(uint32_t, SyncWait, (const void* pSync, uint64_t timeout), pSync, timeout) \
    NVN_PROC(void, EventSignal, (void* pEvent, uint32_t mode, uint32_t value), pEvent, mode, value) \
    NVN_PROC(uint32_t, EventGetValue, (const void* pEvent), pEvent) \
    NVN_PROC(uint64_t, DeviceGetTimestampInNanoseconds, (const void* pDevice, const void* pCounterData), pDevice, pCounterData) \
    NVN_PROC(void, TextureBuilderSetSize2D, (void* pBuilder, int32_t width, int32_t height), pBuilder, width, height) \
    NVN_PROC(void, WindowBuilderSetDefaults, (void* pBuilder), pBuilder) \
    NVN_PROC(void, WindowBuilderSetDevice, (void* pBuilder, void* pDevice), pBuilder, pDevice) \
    NVN_PROC(void, WindowBuilderSetNativeWindow, (void* pBuilder, void* pNativeWindow), pBuilder, pNativeWindow) \
    NVN_PROC(void, WindowBuilderSetTextures, (void* pBuilder, int32_t numTextures, void* const* ppTextures), pBuilder, numTextures, ppTextures) \
    NVN_PROC(void, WindowBuilderSetNumActiveTextures, (void* pBuilder, int32_t numActiveTextures), pBuilder, numActiveTextures) \
    NVN_PROC(void, WindowBuilderSetPresentInterval, (void* pBuilder, int32_t presentInterval), pBuilder, presentInterval) \
    NVN_PROC(uint32_t, WindowInitialize, (void* pWindow, const void* pBuilder), pWindow, pBuilder) \
    NVN_PROC(void, WindowFinalize, (void* pWindow), pWindow) \
    NVN_PROC(uint32_t, WindowAcquireTexture, (void* pWindow, void* pSync, int32_t* pTextureIndex), pWindow, pSync, pTextureIndex) \
    NVN_PROC(void, WindowSetCrop, (void* pWindow, int32_t x, int32_t y, int32_t width, int32_t height), pWindow, x, y, width, height) \
    NVN_PROC(void, WindowSetNumActiveTextures, (void* pWindow, int32_t numActiveTextures), pWindow, numActiveTextures) \
    NVN_PROC(void, WindowSetPresentInterval, (void* pWindow, int32_t presentInterval), pWindow, presentInterval) \
    NVN_PROC(void, CommandBufferSetTexturePool, (void* pCmd, const void* pPool), pCmd, pPool) \
    NVN_PROC(void, CommandBufferSetSamplerPool, (void* pCmd, const void* pPool), pCmd, pPool) \
    NVN_PROC(void, CommandBufferSetShaderScratchMemory, (void* pCmd, void* pPool, int64_t offset, uint64_t size), pCmd, pPool, offset, size) \
    NVN_PROC(void, CommandBufferSetComputeWorkloadPriority, (void* pCmd, uint32_t priority), pCmd, priority)

// The same with a command buffer and floats: NVN_PROC(name after "nvn", parameters, command buffer, floats)
#define NVN_FLOAT_PROC_LIST(NVN_PROC) \
    NVN_PROC(SamplerBuilderSetLodClamp, (void* pBuilder, float min, float max), pBuilder, min, max) \
    NVN_PROC(SamplerBuilderSetLodBias, (void* pBuilder, float bias), pBuilder, bias) \
    NVN_PROC(SamplerBuilderSetMaxAnisotropy, (void* pBuilder, float max), pBuilder, max) \
    NVN_PROC(CommandBufferSetLineWidth, (void* pCmd, float width), pCmd, width) \
    NVN_PROC(CommandBufferSetPointSize, (void* pCmd, float size), pCmd, size) \
    NVN_PROC(CommandBufferSetDepthRange, (void* pCmd, float nearValue, float farValue), pCmd, nearValue, farValue) \
    NVN_PROC(CommandBufferSetPolygonOffsetClamp, (void* pCmd, float factor, float units, float clamp), pCmd, factor, units, clamp)

// The getters whose result is a float: NVN_PROC(name after "nvn", parameters, arguments)
#define NVN_FLOAT_RESULT_PROC_LIST(NVN_PROC) \
    NVN_PROC(SamplerGetLodBias, (const void* pSampler), pSampler) \
    NVN_PROC(SamplerGetMaxAnisotropy, (const void* pSampler), pSampler)

// The same with floats and integers: NVN_PROC(name after "nvn", parameters, command buffer, (floats), integers)
#define NVN_MIXED_PROC_LIST(NVN_PROC) \
    NVN_PROC(CommandBufferClearDepthStencil, (void* pCmd, float depth, uint32_t depthMask, int32_t stencil, int32_t stencilMask), pCmd, (depth), depthMask, stencil, stencilMask) \
    NVN_PROC(CommandBufferSetDepthBounds, (void* pCmd, uint32_t enable, float nearValue, float farValue), pCmd, (nearValue, farValue), enable)
