#pragma once

#include "engine/engine_Boundary.h"
#include "guest/guest_Context.h"
#include "nn/types.h"

/// The game's one controller: a Pro Controller as player No. 1, whatever the PC has (ounce_PlayerInput.h)
namespace nn::hid {

/// The states of all styles share one layout
struct NpadState {
    s64 samplingNumber;
    u64 buttons;
    s32 leftStick[2], rightStick[2];
    u32 attributes;   ///< bit 0: connected
    u32 reserved;
};
static_assert(sizeof(NpadState) == 0x28);
struct NpadFullKeyState : NpadState {};
struct NpadHandheldState : NpadState {};
struct NpadJoyDualState : NpadState {};
struct NpadJoyLeftState : NpadState {};
struct NpadJoyRightState : NpadState {};

struct NpadStyleSet {
    u32 bits;   ///< bit 0: a full-key controller
};
enum NpadJoyHoldType : s32;

/// The newest first: how many. The caller, which the log names
GUEST_REPLACE_SDK(_ZN2nn3hid13GetNpadStatesEPNS0_16NpadFullKeyStateEiRKj)
s32 GetNpadStates(NpadFullKeyState* pOut, s32 count, const u32& id, guest::ReturnAddress caller);
GUEST_REPLACE_SDK(_ZN2nn3hid13GetNpadStatesEPNS0_17NpadHandheldStateEiRKj)
s32 GetNpadStates(NpadHandheldState* pOut, s32 count, const u32& id, guest::ReturnAddress caller);
GUEST_REPLACE_SDK(_ZN2nn3hid13GetNpadStatesEPNS0_16NpadJoyDualStateEiRKj)
s32 GetNpadStates(NpadJoyDualState* pOut, s32 count, const u32& id, guest::ReturnAddress caller);
GUEST_REPLACE_SDK(_ZN2nn3hid13GetNpadStatesEPNS0_16NpadJoyLeftStateEiRKj)
s32 GetNpadStates(NpadJoyLeftState* pOut, s32 count, const u32& id, guest::ReturnAddress caller);
GUEST_REPLACE_SDK(_ZN2nn3hid13GetNpadStatesEPNS0_17NpadJoyRightStateEiRKj)
s32 GetNpadStates(NpadJoyRightState* pOut, s32 count, const u32& id, guest::ReturnAddress caller);
GUEST_REPLACE_SDK() u32 GetNpadStyleSet(const u32& id);

struct ControllerSupportResultInfo {
    u8 playerCount;
    u8 reserved[3];
    u32 selectedId;
};
struct ControllerSupportArg;
/// The controller applet: one player, No. 1, chosen at once
GUEST_REPLACE_SDK() u32 ShowControllerSupport(ControllerSupportResultInfo* pOut, const ControllerSupportArg& argument);

GUEST_ANSWER_SDK(0, "nothing to start: the host's controllers are read when the game asks") void InitializeNpad();
GUEST_ANSWER_SDK(0, "nothing to start: the keyboard is part of the one controller") void InitializeKeyboard();
GUEST_ANSWER_SDK(0, "nothing to start: the mouse is part of the one controller") void InitializeMouse();
GUEST_ANSWER_SDK(0, "nothing to do: the one controller stays") void DisconnectNpad(const u32& id);
GUEST_ANSWER_SDK(0, "nothing to do: a full-key controller is held one way") void SetNpadJoyHoldType(NpadJoyHoldType type);
GUEST_ANSWER_SDK(0, "nothing to do: there is player No. 1 alone") void SetSupportedNpadIdType(const u32* pIds, u64 count);
GUEST_ANSWER_SDK(0, "nothing to do: the one controller is a full-key one, which every game takes",
                 _ZN2nn3hid24SetSupportedNpadStyleSetENS_4util10BitFlagSetILi32ENS0_12NpadStyleTagEEE)
void SetSupportedNpadStyleSet(NpadStyleSet styles);

// A Joy-Con 2 or a USB mouse as a pointer (Nmouse), and a Joy-Con 2's mouse sensor (Jcms): the host has neither
struct NmouseHandle {
    u64 value;
};
struct NmouseTypeSet;
struct JcmsHandle;
struct JcmsType;
GUEST_ANSWER_SDK(0, "0 handles: no pointer") s32 GetNmouseHandles(NmouseHandle* pOut, s32 count, u32 id);
GUEST_ANSWER_SDK(0, "false, nothing written: no pointer", _ZN2nn3hid16GetNmouseTypeSetEPNS_4util10BitFlagSetILi32ENS0_10NmouseTypeEEENS0_12NmouseHandleE)
bool GetNmouseTypeSet(NmouseTypeSet* pOut, NmouseHandle handle);
GUEST_ANSWER_SDK(0, "nothing to end: no pointer") void FinalizeNmouse();
GUEST_ANSWER_SDK(0, "handle 0: no mouse sensor; the handle is only passed back") u32 GetJcmsHandle(const u32& id, const JcmsType& type);
GUEST_ANSWER_SDK(0, "0 (success): no mouse sensor") u32 StartJcms(const JcmsHandle& handle);
GUEST_ANSWER_SDK(0, "0 (success): no mouse sensor") u32 StopJcms(const JcmsHandle& handle);
GUEST_ANSWER_SDK(0, "nothing to end: no mouse sensor") void FinalizeJcms();

}  // namespace nn::hid
