#pragma once

#include <cstdint>

#include "host/host_Settings.h"

/// The PC's window, sound and pads, all on the SDL3 the executable links (ounce/builder/src/sdl.rs). Nothing here knows the
/// renderer or the game: boot hands over the settings' keys and a table of functions.
namespace host::media {

/// The settings that the window, the sound and the pads read (boot, before anything here starts)
struct MediaSettings {
    SettingKey<bool> headless;   ///< no window, and none of the PC's pads
    SettingKey<bool> fullscreen;
    SettingKey<const char*> windowSize;   ///< <w>x<h>
    SettingKey<int64_t> displayHz;        ///< without a window: its refresh rate

    SettingKey<bool> noPads;
    SettingKey<bool> padsInBackground;   ///< they count, and rumble, while another window is in front
    SettingKey<int64_t> rumblePercent;
    SettingKey<bool> hdRumble;
    SettingKey<int64_t> stickDeadZone;   ///< 0 to 5 (CutStickAxis)
    SettingKey<bool> stickInvertX, stickInvertY;
    SettingKey<bool> motion;
    SettingKey<int64_t> motionPercentX, motionPercentY;
    SettingKey<bool> motionInvertX, motionInvertY;
    SettingKey<int64_t> motionDeadZone;   ///< 0 tight, 1 standard, 2 loose
    SettingKey<bool> logMotion;
};
void SetMediaSettings(const MediaSettings& settings);
const MediaSettings& GetMediaSettings();

/// SDL's part for `flags` (SDL_INIT_*) started, SDL itself first. False: GetSdlError says why
bool StartSdl(uint32_t flags);
const char* GetSdlError();
/// A hint before that part starts; one SDL does not know is nothing
void SetSdlHint(const char* pName, const char* pValue);
/// An error, on stderr and in a dialog
void ShowErrorBox(const char* pTitle, const char* pText);

}  // namespace host::media
