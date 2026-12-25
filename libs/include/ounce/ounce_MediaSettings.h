#pragma once

#include "host/media/host_Sdl.h"
#include "ounce/ounce_SettingKeys.h"

namespace ounce {

/// The settings of the window, the sound and the pads (host::media::SetMediaSettings)
inline constexpr host::media::MediaSettings kMediaSettings{
    .headless = setting::HEADLESS,
    .fullscreen = setting::FULLSCREEN,
    .windowSize = setting::WINDOW_SIZE,
    .displayHz = setting::DISPLAY_HZ,
    .noPads = setting::NO_SDL,
    .padsInBackground = setting::PADS_IN_BACKGROUND,
    .rumblePercent = setting::RUMBLE,
    .hdRumble = setting::HD_RUMBLE,
    .stickDeadZone = setting::STICK_DEAD_ZONE,
    .stickInvertX = setting::STICK_INVERT_X,
    .stickInvertY = setting::STICK_INVERT_Y,
    .motion = setting::MOTION,
    .motionPercentX = setting::MOTION_SENS_X,
    .motionPercentY = setting::MOTION_SENS_Y,
    .motionInvertX = setting::MOTION_INVERT_X,
    .motionInvertY = setting::MOTION_INVERT_Y,
    .motionDeadZone = setting::MOTION_DEAD_ZONE,
    .logMotion = setting::LOG_MOTION,
};

}  // namespace ounce
