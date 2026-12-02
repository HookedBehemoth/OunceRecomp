#pragma once

#include <stdint.h>

// The NVN entry points the translated code calls, one line each: NVN_PROC(result, name after "nvn", parameters, arguments).
// The game's executable makes a function for each line (games/oot/patches/frame_spine.c) that calls the renderer's function
// of that name. Only integer and pointer arguments so far. Read as C and as C++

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
    NVN_PROC(void, CommandBufferReportCounter, (void* pCmd, uint32_t type, uint64_t address), pCmd, type, address) \
    NVN_PROC(void, CommandBufferCallCommands, (void* pCmd, int32_t count, const uint64_t* pHandles), pCmd, count, pHandles) \
    NVN_PROC(void, CommandBufferSetConservativeRasterEnable, (void* pCmd, uint32_t enable), pCmd, enable) \
    NVN_PROC(void, CommandBufferSetConservativeRasterMode, (void* pCmd, uint32_t mode, uint32_t bits), pCmd, mode, bits) \
    NVN_PROC(uint32_t, MemoryPoolGetFlags, (void* pPool), pPool) \
    NVN_PROC(void, MemoryPoolFlushMappedRange, (void* pPool, int64_t offset, uint64_t size), pPool, offset, size)
