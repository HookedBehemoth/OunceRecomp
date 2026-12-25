#pragma once

#include "engine/engine_Boundary.h"
#include "nn/hid/hid_Npad.h"
#include "nn/types.h"

namespace nn::hid {

/// Which sensor: no matter here, as there is one
struct SixAxisSensorHandle {
    u32 value;
};
struct SixAxisSensorState {
    s64 deltaTimeNs;      ///< since the reading before
    s64 samplingNumber;   ///< goes up by one a reading
    f32 acceleration[3];      ///< G
    f32 angularVelocity[3];   ///< turns a second
    f32 angle[3];             ///< turns
    f32 direction[3][3];
    u32 attributes;   ///< bit 0: connected
    u32 reserved;
};
static_assert(sizeof(SixAxisSensorState) == 0x60);
enum GyroscopeZeroDriftMode : s32;

/// How many the controller has; as many as `count` are written. Never fewer than three: OoT asks for two (a Joy-Con pair's) and
/// runs its motion path only when three come back, the third the console's own, which it reads through Jcms
GUEST_REPLACE_SDK(_ZN2nn3hid23GetSixAxisSensorHandlesEPNS0_19SixAxisSensorHandleEiRKjNS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE)
s32 GetSixAxisSensorHandles(SixAxisSensorHandle* pOut, s32 count, const u32& id, NpadStyleSet style);
/// The newest first: how many. With a gyroscope and Motion controls on, the state that OoT aims with (host_Motion.h: built as the
/// console builds it); else a controller that lies still
GUEST_REPLACE_SDK() s32 GetSixAxisSensorStates(SixAxisSensorState* pOut, s32 count, const SixAxisSensorHandle& handle);

GUEST_ANSWER_SDK(0, "nothing to start: the readings come while Motion controls are on") void StartSixAxisSensor(const SixAxisSensorHandle& handle);
GUEST_ANSWER_SDK(0, "nothing to set: host_Motion.h drops the drift by its own thresholds")
void SetGyroscopeZeroDriftMode(const SixAxisSensorHandle& handle, const GyroscopeZeroDriftMode& mode);

}  // namespace nn::hid
