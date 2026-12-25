#pragma once

#include <stdint.h>

#include "nvn/nvn_Object.h"

// The NVN entry points the translated code calls (objects, memory, submission: a command goes to the renderer,
// The game's executable makes a function for each line (games/oot/patches/frame_spine.c) that calls the renderer's function
// of that name. Read as C and as C++

#define NVN_PROC_LIST(NVN_PROC) \
    NVN_PROC(void, DeviceGetInteger, (const NvnDeviceObject* pDevice, uint32_t info, int32_t* pValue), pDevice, info, pValue) \
    NVN_PROC(void, DeviceSetWindowOriginMode, (NvnDeviceObject* pDevice, uint32_t mode), pDevice, mode) \
    NVN_PROC(void, DeviceSetDepthMode, (NvnDeviceObject* pDevice, uint32_t mode), pDevice, mode) \
    NVN_PROC(uint32_t, DeviceRegisterFastClearColor, (NvnDeviceObject* pDevice, const float* pColor, uint32_t format), pDevice, pColor, format) \
    NVN_PROC(void, DeviceBuilderSetDefaults, (NvnDeviceBuilderObject* pBuilder), pBuilder) \
    NVN_PROC(void, DeviceBuilderSetFlags, (NvnDeviceBuilderObject* pBuilder, uint32_t flags), pBuilder, flags) \
    NVN_PROC(uint32_t, DeviceInitialize, (NvnDeviceObject* pDevice, const NvnDeviceBuilderObject* pBuilder), pDevice, pBuilder) \
    NVN_PROC(void, DeviceInstallDebugCallback, (NvnDeviceObject* pDevice, uint64_t callback, uint64_t userData, uint32_t enable), pDevice, callback, userData, enable) \
    NVN_PROC(void, InstallGlobalDebugCallback, (uint64_t callback, uint64_t userData), callback, userData) \
    NVN_PROC(uint64_t, DeviceGetTimestampInNanoseconds, (const NvnDeviceObject* pDevice, const void* pCounterData), pDevice, pCounterData)
