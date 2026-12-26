// The runtime's and the renderer's side of host's window (host/media/host_Window.h): what it tells, and to whom
#include "ounce_Window.h"

#include <atomic>
#include <cstdio>
#include <cstring>

#include "game_hooks.h"
#include "hos.h"
#include "host/host_Log.h"
#include "host/media/host_Sdl.h"
#include "host/media/host_Window.h"
#include "ounce/ounce_MediaSettings.h"
#include "ounce/ounce_Picture.h"
#include "ounce/ounce_SettingKeys.h"
#include "ounce_InputRecording.h"
#include "ounce/ounce_RendererOptions.h"
#include "vk_Renderer.h"
#include "vk_Viewer.h"

extern "C" {
extern volatile int64_t hos_present_count;   // (ounce_Presents.cpp)
}

namespace ounce {

namespace {

/// debug.resize=<w>x<h>@<present>[+<w>x<h>@<present>...] resizes as a window would, for headless tests
void RunDebugResize() {
    static const char* s_pNext = host::GetSettings().Get(setting::DBG_RESIZE);   // ("": none, or none left)
    int width, height;
    long long present;
    if (*s_pNext == 0 || std::sscanf(s_pNext, "%dx%d@%lld", &width, &height, &present) != 3 || hos_present_count < present) return;
    const char* pEnd = std::strpbrk(s_pNext, "+,");
    s_pNext = pEnd && *pEnd == '+' ? pEnd + 1 : "";
    host::Log("display: debug.resize to %dx%d", width, height);
    vk::ResizePresents(width, height);
    host::media::GetWindow().NoteSize(width, height);
}

}  // namespace

void SetUpWindow() {
    host::media::SetMediaSettings(kMediaSettings);
    host::media::GetWindow().SetClient({
        .pName = "OunceRecomp",
        .pAppId = "io.github.HookedBehemoth.OunceRecomp",   // (a desktop entry names it as its StartupWMClass)
        .getAspect = GetPictureAspect,
        .start = StartRenderer,
        .resize = vk::ResizePresents,
        .settle =
            [](int width, int height) {
                if (InputRecording::IsWanted()) GetInputRecording().NoteResize(width, height);
                ResizeFrame({static_cast<uint32_t>(width), static_cast<uint32_t>(height)});
            },
        .togglePanel = vk::ToggleViewer,
        .toggleMonitor = vk::ToggleMonitor,
        .isPanelOpen = vk::IsViewerOpen,
        .sendPanel = vk::SendViewerEvent,
    });
}

}  // namespace ounce

/// (ounce_Presents.cpp: the Presentation Thread, after each present)
extern "C" void hos_display_presented(void) {
    ounce::RunDebugResize();
    host::media::GetWindow().OnPresented();
}
