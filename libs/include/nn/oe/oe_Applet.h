#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

/// The console around the game: docked, or in the hand with handheld_profile, always in front, in the language of the setting. It
/// has nothing to tell the game
namespace nn::settings {
struct LanguageCode {
    char text[8];   ///< "en-US"
};
}  // namespace nn::settings

namespace nn::oe {

enum class CpuBoostMode : int;
enum class FocusHandlingMode : int;
enum class OperationMode : s32 { Handheld, Console };
enum class PerformanceMode : s32 { Normal, Boost };
/// Of the game's frame over the display's size
enum class GraphicsScale : s32 { Full, FourFifths, TwoThirds };
struct DisplayVersion {
    char text[16];
};

GUEST_REPLACE_SDK() void Initialize();
GUEST_REPLACE_SDK() void FinishStartupLogo();
GUEST_REPLACE_SDK() settings::LanguageCode GetDesiredLanguage();
GUEST_REPLACE_SDK() void GetDisplayVersion(DisplayVersion* pOut);
GUEST_REPLACE_SDK() OperationMode GetOperationMode();
GUEST_REPLACE_SDK() PerformanceMode GetPerformanceMode();
/// Full for an Output resolution that was chosen; the game's own 2048 x 1152 is four fifths of 2560 x 1440
GUEST_REPLACE_SDK() GraphicsScale GetCurrentGraphicsScale();
/// ns since the start (nn::TimeSpan)
GUEST_REPLACE_SDK() s64 GetProgramTotalActiveTime();
/// Waits for good: there is never a message
GUEST_REPLACE_SDK() u32 PopNotificationMessage();

GUEST_ANSWER_SDK(0, "false: there is never a message") bool TryPopNotificationMessage(u32* pOut);
GUEST_ANSWER_SDK(1, "in focus: the game goes on behind another window") s32 GetCurrentFocusState();
GUEST_ANSWER_SDK(0, "nothing to do: the PC has its own clocks") void SetCpuBoostMode(CpuBoostMode mode);
GUEST_ANSWER_SDK(0, "nothing to do: the focus never changes") void SetFocusHandlingMode(FocusHandlingMode mode);
GUEST_ANSWER_SDK(0, "nothing to do: there is never a message") void SetOperationModeChangedNotificationEnabled(bool isEnabled);
GUEST_ANSWER_SDK(0, "nothing to do: there is never a message") void SetPerformanceModeChangedNotificationEnabled(bool isEnabled);
GUEST_ANSWER_SDK(0, "nothing to do: there is never a message") void SetGraphicsScaleChangedNotificationEnabled(bool isEnabled);
GUEST_ANSWER_SDK(0, "nothing to do: there is never a message") void SetResumeNotificationEnabled(bool isEnabled);
GUEST_ANSWER_SDK(0, "nothing to do: the PC's screen saver is its own") void SetUserInactivityDetectionTimeExtended(bool isExtended);

}  // namespace nn::oe
