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
#include "ounce/ounce_SettingKeys.h"
#include "vk_api.h"

extern "C" {
int rx_start(int window);                    // (ounce_RxBackend.cpp)
void hos_input_rec_resize(int w, int h);     // (runtime/nn_hid.c: an input recording's window sizes)
extern float hos_aspect_ratio;               // (runtime/hos_main.c)
extern volatile int64_t hos_present_count;   // (runtime/nn_vi.c)
}

namespace ounce {

namespace {

using host::media::PanelEvent;

int ToRenderer(PanelEvent::Kind kind) {
    switch (kind) {
        case PanelEvent::Kind::Motion: return RENDERER_OVL_MOTION;
        case PanelEvent::Kind::Button: return RENDERER_OVL_BUTTON;
        case PanelEvent::Kind::Wheel: return RENDERER_OVL_WHEEL;
        case PanelEvent::Kind::Key: return RENDERER_OVL_KEY;
        case PanelEvent::Kind::Text: return RENDERER_OVL_TEXT;
        case PanelEvent::Kind::Leave: break;
    }
    return RENDERER_OVL_LEAVE;
}

/// The display-list viewer's panel (renderer/vk_overlay.cpp, docs/dlist.md)
void SendPanel(const PanelEvent& event) {
    RendererOverlayEvent out{};
    out.kind = ToRenderer(event.kind);
    out.x = event.x;
    out.y = event.y;
    out.wheel = event.wheel;
    out.button = event.button;
    out.down = event.isDown;
    out.scancode = event.scancode;
    out.mod = event.modifiers;
    static_assert(sizeof(out.text) == sizeof(event.text));
    std::memcpy(out.text, event.text, sizeof(out.text));
    renderer_overlay_event(&out);
}

/// debug.resize=<w>x<h>@<present>[+<w>x<h>@<present>...] resizes as a window would, for headless tests
void RunDebugResize() {
    static const char* s_pNext = host::GetSettings().Get(setting::DBG_RESIZE);   // ("": none, or none left)
    int width, height;
    long long present;
    if (*s_pNext == 0 || std::sscanf(s_pNext, "%dx%d@%lld", &width, &height, &present) != 3 || hos_present_count < present) return;
    const char* pEnd = std::strpbrk(s_pNext, "+,");
    s_pNext = pEnd && *pEnd == '+' ? pEnd + 1 : "";
    host::Log("display: debug.resize to %dx%d", width, height);
    renderer_resize(width, height);
    host::media::GetWindow().NoteSize(width, height);
}

}  // namespace

void SetUpWindow() {
    host::media::SetMediaSettings({
        .headless = setting::HEADLESS,
        .fullscreen = setting::FULLSCREEN,
        .windowSize = setting::WINDOW_SIZE,
        .displayHz = setting::DISPLAY_HZ,
        .noPads = setting::NO_SDL,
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
    });
    host::media::GetWindow().SetClient({
        .pName = "OunceRecomp",
        .pAppId = "io.github.HookedBehemoth.OunceRecomp",   // (a desktop entry names it as its StartupWMClass)
        .getAspect = [] { return hos_aspect_ratio; },
        .start = [](bool hasWindow) { rx_start(hasWindow); },
        .resize = renderer_resize,
        .settle =
            [](int width, int height) {
                hos_input_rec_resize(width, height);
                game_frame_size(static_cast<uint32_t>(width), static_cast<uint32_t>(height), 0);
            },
        .togglePanel = [] { renderer_overlay_toggle(); },
        .isPanelOpen = [] { return renderer_overlay_open() != 0; },
        .sendPanel = SendPanel,
    });
}

}  // namespace ounce

/// (runtime/nn_vi.c: the Presentation Thread, after each present)
extern "C" void hos_display_presented(void) {
    ounce::RunDebugResize();
    host::media::GetWindow().OnPresented();
}
