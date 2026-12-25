#pragma once

#include "engine/engine_Boundary.h"
#include "nn/hid/hid_Npad.h"
#include "nn/types.h"

/// The controller's two motors, which the SDK's own classes (VibrationNode, VibrationPlayer) drive: linear ones, a side each,
/// always there and allowed
namespace nn::hid {

struct VibrationDeviceHandle {
    u8 styleIndex;    ///< 3: a full-key controller
    u8 playerNumber;
    u8 deviceIndex;   ///< 0 left, 1 right
    u8 reserved;
};
struct VibrationValue {
    f32 amplitudeLow, frequencyLow;     ///< 0 to 1; Hz
    f32 amplitudeHigh, frequencyHigh;
};
struct VibrationDeviceInfo {
    enum class Type : u32 { Unknown, LinearResonantActuator };
    enum class Position : u32 { None, Left, Right };
    Type type;
    Position position;
};
struct VibrationGcErmCommand;

GUEST_REPLACE_SDK(_ZN2nn3hid25GetVibrationDeviceHandlesEPNS0_21VibrationDeviceHandleEiRKjNS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE)
s32 GetVibrationDeviceHandles(VibrationDeviceHandle* pOut, s32 count, const u32& id, NpadStyleSet style);
GUEST_REPLACE_SDK() u32 GetVibrationDeviceInfo(VibrationDeviceInfo* pOut, const VibrationDeviceHandle& handle);
GUEST_REPLACE_SDK() void SendVibrationValue(const VibrationDeviceHandle& handle, const VibrationValue& value);
GUEST_ANSWER_SDK(0, "nothing to start: the motors are the host's") void InitializeVibrationDevice(const VibrationDeviceHandle& handle);
GUEST_ANSWER_SDK(0, "false: the controller is no Joy-Con 2") bool IsOunceVibrationDeviceMounted(const VibrationDeviceHandle& handle);

namespace detail {
GUEST_REPLACE_SDK() u32 GetVibrationDeviceInfo(VibrationDeviceInfo* pOut, const VibrationDeviceHandle& handle);
GUEST_REPLACE_SDK() u32 SendVibrationValue(const VibrationDeviceHandle& handle, const VibrationValue& value);
GUEST_REPLACE_SDK() u32 SendVibrationValues(const VibrationDeviceHandle* pHandles, const VibrationValue* pValues, s32 count);
/// Sent at once: nothing waits for the flush
GUEST_REPLACE_SDK() u32 EnqueueVibrationValue(const VibrationDeviceHandle& handle, const VibrationValue& value);
/// Silence
GUEST_REPLACE_SDK() u32 GetActualVibrationValue(VibrationValue* pOut, const VibrationDeviceHandle& handle);
GUEST_REPLACE_SDK() u32 IsVibrationPermitted(bool* pOut);
GUEST_REPLACE_SDK() u32 IsVibrationDeviceMounted(bool* pOut, const VibrationDeviceHandle& handle);
/// Stop: a GameCube controller's motor, which there is none of
GUEST_REPLACE_SDK(_ZN2nn3hid6detail30GetActualVibrationGcErmCommandEPNS0_21VibrationGcErmCommandERKNS0_21VibrationDeviceHandleE)
u32 GetActualVibrationGcErmCommand(u32* pOut, const VibrationDeviceHandle& handle);
GUEST_ANSWER_SDK(0, "0 (success): the vibration_strength setting decides") u32 PermitVibration(bool isPermitted);
GUEST_ANSWER_SDK(0, "0 (success): always permitted") u32 BeginPermitVibrationSession();
GUEST_ANSWER_SDK(0, "0 (success): always permitted") u32 EndPermitVibrationSession();
GUEST_ANSWER_SDK(0, "0 (success): the motors are the host's") u32 InitializeVibrationDevice(const VibrationDeviceHandle& handle);
GUEST_ANSWER_SDK(0, "0 (success): no GameCube controller") u32 SendVibrationGcErmCommand(const VibrationDeviceHandle& handle, const VibrationGcErmCommand& command);
GUEST_ANSWER_SDK(0, "0 (success): each value was sent when it was given") u32 FlushEnqueuedVibrationValues();
}  // namespace detail

}  // namespace nn::hid
