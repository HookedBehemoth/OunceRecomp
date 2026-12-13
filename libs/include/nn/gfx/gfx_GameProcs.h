#pragma once

#include "engine/engine_Boundary.h"
#include "nn/gfx/gfx_NvnObject.h"
#include "nn/types.h"

// The game's own NVN procs: the slots its code calls NVN through, filled at boot by the driver's getter

namespace nn::gfx {

/// The game's NVN proc slots filled, each with the proc of its name the getter gives for the device (null: the
/// bootstrap loader's getter, before the device is made): 735 names in the game's order, not the slots'
/// (nvn_procs_load)
GUEST_REPLACE(nvn_procs_load) void LoadGameProcs(NvnDeviceObject* pDevice, engine::GuestCode getProcAddress);
/// The getter, the driver's nvnDeviceGetProcAddress: the proc of the name
GUEST_CODE() u64 CallGetProcAddress(engine::GuestCode code, NvnDeviceObject* pDevice, const char* pName);

}  // namespace nn::gfx
