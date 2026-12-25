#include "host/media/host_Sdl.h"

#include <SDL3/SDL.h>

#include <cstdio>

#include "host/host_Log.h"
#include "host/host_Mutex.h"

namespace host::media {

namespace {

constinit MediaSettings s_Settings{};

void StartOnce() {
    static constinit Once s_Once;
    s_Once.Run([] {
        const int version = SDL_GetVersion();
        Log("sdl: SDL %d.%d.%d", SDL_VERSIONNUM_MAJOR(version), SDL_VERSIONNUM_MINOR(version), SDL_VERSIONNUM_MICRO(version));
        // (with no window nothing reads SDL's quit event: SDL's own SIGINT and SIGTERM handlers turned a SIGTERM into that
        // event, and the run went on until SIGKILL. The hint before SDL's first part, the sound's, which starts its events and
        // with them those handlers)
        if (GetSettings().Get(s_Settings.headless)) SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    });
}

}  // namespace

void SetMediaSettings(const MediaSettings& settings) { s_Settings = settings; }
const MediaSettings& GetMediaSettings() { return s_Settings; }

bool StartSdl(uint32_t flags) {
    StartOnce();
    return SDL_InitSubSystem(flags);
}

const char* GetSdlError() { return SDL_GetError(); }

void SetSdlHint(const char* pName, const char* pValue) {
    StartOnce();
    SDL_SetHint(pName, pValue);
}

void ShowErrorBox(const char* pTitle, const char* pText) {
    std::fprintf(stderr, "%s: %s\n", pTitle, pText);
    StartOnce();
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, pTitle, pText, nullptr);
}

}  // namespace host::media
