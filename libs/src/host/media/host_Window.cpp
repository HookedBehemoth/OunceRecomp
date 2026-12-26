#include "host/media/host_Window.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "host/host_File.h"
#include "host/host_Log.h"
#include "host/host_Process.h"
#include "host/media/host_Gamepads.h"
#include "host/media/host_Sdl.h"

namespace host::media {

namespace {

constinit Window s_Window;

constexpr int kPollMs = 4;
constexpr int64_t kSettleNs = 250000000;
constexpr int64_t kRefreshAskNs = 1000000000;
constexpr int kDefaultWidth = 1280, kDefaultHeight = 720, kLeastSize = 64;

/// SDL's scancodes (USB HID usages) as Windows' virtual keys
struct KeyPlace {
    SDL_Scancode scancode;
    Key key;
};
constexpr Key Next(Key first, int offset) { return static_cast<Key>(static_cast<int>(first) + offset); }
/// `count` keys in a row, in both numberings
struct KeyRun {
    SDL_Scancode first;
    Key key;
    int count;
};
constexpr KeyRun kKeyRuns[] = {
    {SDL_SCANCODE_A, Key::LetterA, 26},
    {SDL_SCANCODE_1, Next(Key::Digit0, 1), 9},
    {SDL_SCANCODE_F1, Key::F1, 12},
    {SDL_SCANCODE_KP_1, Next(Key::Pad0, 1), 9},
};
/// SDL's order from 1: left, middle, right, and the two at the side
constexpr Key kMouseButtons[] = {Key::MouseLeft, Key::MouseMiddle, Key::MouseRight, Key::Mouse4, Key::Mouse5};
constexpr int kMouseButtonCount = 5;
constexpr KeyPlace kKeyPlaces[] = {
    {SDL_SCANCODE_0, Key::Digit0},
    {SDL_SCANCODE_RETURN, Key::Return},
    {SDL_SCANCODE_KP_ENTER, Key::Return},
    {SDL_SCANCODE_ESCAPE, Key::Escape},
    {SDL_SCANCODE_BACKSPACE, Key::Backspace},
    {SDL_SCANCODE_TAB, Key::Tab},
    {SDL_SCANCODE_SPACE, Key::Space},
    {SDL_SCANCODE_MINUS, Key::Minus},
    {SDL_SCANCODE_EQUALS, Key::Plus},
    {SDL_SCANCODE_LEFTBRACKET, Key::LeftBracket},
    {SDL_SCANCODE_RIGHTBRACKET, Key::RightBracket},
    {SDL_SCANCODE_BACKSLASH, Key::Backslash},
    {SDL_SCANCODE_SEMICOLON, Key::Semicolon},
    {SDL_SCANCODE_APOSTROPHE, Key::Apostrophe},
    {SDL_SCANCODE_GRAVE, Key::Grave},
    {SDL_SCANCODE_COMMA, Key::Comma},
    {SDL_SCANCODE_PERIOD, Key::Period},
    {SDL_SCANCODE_SLASH, Key::Slash},
    {SDL_SCANCODE_CAPSLOCK, Key::CapsLock},
    {SDL_SCANCODE_PAUSE, Key::Pause},
    {SDL_SCANCODE_INSERT, Key::Insert},
    {SDL_SCANCODE_HOME, Key::Home},
    {SDL_SCANCODE_PAGEUP, Key::PageUp},
    {SDL_SCANCODE_DELETE, Key::Delete},
    {SDL_SCANCODE_END, Key::End},
    {SDL_SCANCODE_PAGEDOWN, Key::PageDown},
    {SDL_SCANCODE_RIGHT, Key::Right},
    {SDL_SCANCODE_LEFT, Key::Left},
    {SDL_SCANCODE_DOWN, Key::Down},
    {SDL_SCANCODE_UP, Key::Up},
    {SDL_SCANCODE_KP_DIVIDE, Key::PadDivide},
    {SDL_SCANCODE_KP_MULTIPLY, Key::PadMultiply},
    {SDL_SCANCODE_KP_MINUS, Key::PadSubtract},
    {SDL_SCANCODE_KP_PLUS, Key::PadAdd},
    {SDL_SCANCODE_KP_0, Key::Pad0},
    {SDL_SCANCODE_KP_PERIOD, Key::PadDecimal},
    {SDL_SCANCODE_LCTRL, Key::LeftControl},
    {SDL_SCANCODE_LSHIFT, Key::LeftShift},
    {SDL_SCANCODE_LALT, Key::LeftAlt},
    {SDL_SCANCODE_RCTRL, Key::RightControl},
    {SDL_SCANCODE_RSHIFT, Key::RightShift},
    {SDL_SCANCODE_RALT, Key::RightAlt},
    {SDL_SCANCODE_LCTRL, Key::Control},
    {SDL_SCANCODE_RCTRL, Key::Control},
    {SDL_SCANCODE_LSHIFT, Key::Shift},
    {SDL_SCANCODE_RSHIFT, Key::Shift},
    {SDL_SCANCODE_LALT, Key::Alt},
    {SDL_SCANCODE_RALT, Key::Alt},
};
/// Every key by its place on the keyboard
template <typename F>
void ForEachKey(F&& call) {
    for (const KeyRun& run : kKeyRuns) {
        for (int i = 0; i < run.count; ++i) call(run.first + i, Next(run.key, i));
    }
    for (const KeyPlace& place : kKeyPlaces) call(static_cast<int>(place.scancode), place.key);
}

/// The window's title: title.txt's first line, the game's name
void ReadTitle(char* pOut, size_t capacity, const char* pDefault) {
    std::snprintf(pOut, capacity, "%s", pDefault);
    char path[kPathMax];
    GetGameFile(path, sizeof(path), "title.txt");
    FILE* pFile = std::fopen(path, "r");
    if (!pFile) return;
    char line[256];
    if (std::fgets(line, sizeof(line), pFile)) {
        line[std::strcspn(line, "\r\n")] = 0;
        if (line[0]) std::snprintf(pOut, capacity, "%s", line);
    }
    std::fclose(pFile);
}

/// The window's icon: the game folder's icon.bmp, for X11 and the compositors that take one from the window; the others find
/// it through the menu entry
void SetIcon(SDL_Window* pWindow) {
    char path[kPathMax];
    GetGameFile(path, sizeof(path), "icon.bmp");
    if (!GetPathKind(path)) return;
    SDL_Surface* pIcon = SDL_LoadBMP(path);
    if (!pIcon) {
        Log("display: no window icon: %s: %s", path, GetSdlError());
        return;
    }
    SDL_SetWindowIcon(pWindow, pIcon);
    SDL_DestroySurface(pIcon);
}

bool IsClose(const SDL_Event& event) { return event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED; }

/// In the log and on stderr
void ReportNoWindow(const char* pCall) {
    Log("display: %s: %s: no window", pCall, GetSdlError());
    std::fprintf(stderr, "display: %s: %s: no window\n", pCall, GetSdlError());
}

}  // namespace

Window& GetWindow() { return s_Window; }

// ---- the renderer's and the input's side ----

bool Window::CreateSurface(VkInstance_T* pInstance, VkSurfaceKHR_T** ppOut) {
    return SDL_Vulkan_CreateSurface(m_pWindow, pInstance, nullptr, ppOut);
}

void Window::GetPixelSize(int* pWidth, int* pHeight) const { SDL_GetWindowSizeInPixels(m_pWindow, pWidth, pHeight); }

void Window::GetScreenSize(int* pWidth, int* pHeight) const {
    *pWidth = m_ScreenWidth.load(std::memory_order_relaxed);
    *pHeight = m_ScreenHeight.load(std::memory_order_relaxed);
}

int Window::GetRefreshMhz() const {
    const int refresh = m_RefreshMhz.load(std::memory_order_relaxed);
    return refresh != 0 ? refresh : static_cast<int>(GetSettings().Get(GetMediaSettings().displayHz)) * 1000;
}

bool Window::TakeMouse(int32_t* pX, int32_t* pY) {
    *pX = m_MouseX.exchange(0, std::memory_order_seq_cst);
    *pY = m_MouseY.exchange(0, std::memory_order_seq_cst);
    return m_IsMouseCaptured.load(std::memory_order_relaxed);
}

void Window::ReturnMouse(int32_t x, int32_t y) {
    m_MouseX.fetch_add(x, std::memory_order_seq_cst);
    m_MouseY.fetch_add(y, std::memory_order_seq_cst);
}

void Window::NoteSize(int width, int height) {
    m_NewSizeNs.store(NowNs(), std::memory_order_relaxed);
    m_NewSize.store(static_cast<uint64_t>(static_cast<uint32_t>(height)) << 32 | static_cast<uint32_t>(width), std::memory_order_release);
}

void Window::OnPresented() {
    uint64_t size = m_NewSize.load(std::memory_order_acquire);
    if (size == 0 || NowNs() - m_NewSizeNs.load(std::memory_order_relaxed) < kSettleNs) return;
    if (!m_NewSize.compare_exchange_strong(size, 0, std::memory_order_acq_rel, std::memory_order_relaxed)) return;
    if (m_Client.settle) m_Client.settle(static_cast<int>(static_cast<uint32_t>(size)), static_cast<int>(size >> 32));
}

// ---- the start ----

Window::OpenResult Window::Open() {
    if (GetSettings().Get(GetMediaSettings().headless)) return OpenResult::Headless;
    // (before the window and the sound start: Wayland's app_id and X11's WM_CLASS, and the name the sound mixer shows)
    SetSdlHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
    SDL_SetAppMetadata(m_Client.pName, nullptr, m_Client.pAppId);
    SetSdlHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#if defined(__linux__)
    // (SDL tries x11 before wayland. NVIDIA's X11 surface has no mailbox, and an immediate present then drops vblank for
    // every output. Wayland has mailbox. SDL_VIDEO_DRIVER still wins. Under gamescope, which XDG_CURRENT_DESKTOP names (the
    // Steam Deck's game mode), SDL keeps its own order)
    const char* pDesktop = std::getenv("XDG_CURRENT_DESKTOP");
    const bool isGamescope = pDesktop && std::strstr(pDesktop, "gamescope");
    if (!std::getenv("SDL_VIDEO_DRIVER") && !isGamescope) SetSdlHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
#endif
    if (!StartSdl(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        ReportNoWindow("SDL_Init");
        return OpenResult::Failed;
    }
    // (the mode's size in screen units, times its pixel density: in pixels)
    if (const SDL_DisplayMode* pMode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay())) {
        const float density = pMode->pixel_density > 0 ? pMode->pixel_density : 1;
        m_ScreenWidth.store(static_cast<int>(static_cast<float>(pMode->w) * density + 0.5f), std::memory_order_relaxed);
        m_ScreenHeight.store(static_cast<int>(static_cast<float>(pMode->h) * density + 0.5f), std::memory_order_relaxed);
    }
    m_OwnsSdl = true;
    return OpenResult::Ready;
}

void Window::Start() {
    const auto start = [this](bool hasWindow) {
        if (m_Client.start) m_Client.start(hasWindow);
    };
    if (GetSettings().Get(GetMediaSettings().headless) || !m_OwnsSdl) {   // (the renderer still draws, offscreen: screenshots)
        start(false);
        return;
    }
    m_IsAskedFor.store(true, std::memory_order_release);
    m_IsMade.Wait();
    start(true);
    int width = 0, height = 0;   // (a new size while it started)
    GetPixelSize(&width, &height);
    if (width > 0 && height > 0 && m_Client.resize) m_Client.resize(width, height);
    m_IsRendererUp.Set();
}

void Window::Close(const char* pWhy, int code) {
    if (pWhy) Log("display: window closed%s, exiting", pWhy);
    FlushLog();
    ExitProcess(code);
}

/// The window, centred and resizable, at the display's pixel density
void Window::Make() {
    // (the picture's shape when a setting names one, wider or narrower than 16:9: 960 x 720 for 4:3, 1720 x 720 for 21:9)
    const float aspect = m_Client.getAspect ? m_Client.getAspect() : 0;
    int width = aspect > 0.0f ? static_cast<int>(static_cast<float>(kDefaultHeight) * aspect + 0.5f) : kDefaultWidth;
    int height = kDefaultHeight;
    int askedWidth = 0, askedHeight = 0;
    if (std::sscanf(GetSettings().Get(GetMediaSettings().windowSize), "%dx%d", &askedWidth, &askedHeight) == 2 && askedWidth >= kLeastSize &&
        askedHeight >= kLeastSize) {
        width = askedWidth;
        height = askedHeight;
    }
    char title[256];
    ReadTitle(title, sizeof(title), m_Client.pName);
    m_pWindow = SDL_CreateWindow(title, width, height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_VULKAN);
    if (!m_pWindow) {
        ReportNoWindow("SDL_CreateWindow");
        Close(nullptr, 1);
    }
    SDL_SetWindowPosition(m_pWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    m_IsFocused.store(true, std::memory_order_relaxed);
    // (its pixels can differ from the size asked for: a display's scale, a tiling compositor)
    GetPixelSize(&askedWidth, &askedHeight);
    if (askedWidth > 0 && askedHeight > 0) NoteSize(askedWidth, askedHeight);
    SetIcon(m_pWindow);
    if (GetSettings().Get(GetMediaSettings().fullscreen)) SetFullscreen(true);
    UpdateRefresh();
    Log("display: refresh %.3f Hz", m_RefreshMhz.load(std::memory_order_relaxed) / 1000.0);   // (ounce run --like: display_hz)
}

/// The renderer starts on the game's thread: only a close is answered
void Window::WaitForRenderer() {
    SDL_Event event;
    while (!m_IsRendererUp.TryWait()) {
        if (SDL_WaitEventTimeout(&event, kPollMs) && IsClose(event)) Close(" while the back end started", 0);
    }
}

void Window::Run() {
    if (!m_OwnsSdl) {
        for (;;) SleepNs(1000000000);
    }
    SDL_Event event;
    while (!m_IsAskedFor.load(std::memory_order_acquire)) SDL_WaitEventTimeout(&event, 10);   // (nothing to show yet)
    Make();
    m_IsMade.Set();
    WaitForRenderer();
    int64_t refreshAskedNs = NowNs();
    for (;;) {
        GetGamepads().Pump();
        if (NowNs() - refreshAskedNs >= kRefreshAskNs) {   // (it may have moved to another display)
            refreshAskedNs = NowNs();
            UpdateRefresh();
        }
        if (SDL_WaitEventTimeout(&event, kPollMs)) {
            do {
                Handle(event);
            } while (SDL_PollEvent(&event));
        }
        UpdatePanel();
        UpdateKeys();
    }
}

// ---- the events ----

void Window::Handle(const SDL_Event& event) {
    switch (event.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: Close("", 0);
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: OnResized(); break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED: m_IsFocused.store(true, std::memory_order_relaxed); break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            m_IsFocused.store(false, std::memory_order_relaxed);
            ForgetPresses();
            CaptureMouse(false);
            break;
        // (the capture goes with the focus, not with the pointer. Wayland: turning the relative mode on sends a leave in the same
        // millisecond (Mutter), and releasing here dropped the capture before the first motion)
        case SDL_EVENT_WINDOW_MOUSE_LEAVE: SendPanel(PanelEvent::Kind::Leave, event); break;
        case SDL_EVENT_KEY_DOWN: OnKeyDown(event); break;
        case SDL_EVENT_KEY_UP: SendPanel(PanelEvent::Kind::Key, event); break;
        case SDL_EVENT_TEXT_INPUT: SendPanel(PanelEvent::Kind::Text, event); break;
        case SDL_EVENT_MOUSE_WHEEL: SendPanel(PanelEvent::Kind::Wheel, event); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (IsPanelOpen()) {
                SendPanel(PanelEvent::Kind::Button, event);
            } else if (!m_IsMouseCaptured.load(std::memory_order_relaxed)) {
                CaptureMouse(true);
            } else if (event.button.button >= 1 && event.button.button <= kMouseButtonCount) {
                NotePress(kMouseButtons[event.button.button - 1]);
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP: SendPanel(PanelEvent::Kind::Button, event); break;
        case SDL_EVENT_MOUSE_MOTION: OnMouseMotion(event); break;
        default: break;
    }
}

void Window::OnResized() {
    int width = 0, height = 0;
    GetPixelSize(&width, &height);
    if (m_Client.resize) m_Client.resize(width, height);
    NoteSize(width, height);
}

void Window::OnKeyDown(const SDL_Event& event) {
    constexpr SDL_Keymod kAnyModifier = SDL_KMOD_CTRL | SDL_KMOD_SHIFT | SDL_KMOD_ALT | SDL_KMOD_GUI;
    const SDL_Scancode scancode = event.key.scancode;
    const bool isPlain = (event.key.mod & kAnyModifier) == 0, isFirst = !event.key.repeat;
    if (isFirst) {
        ForEachKey([&](int known, Key key) {   // (Enter with Alt is the window's)
            if (known == scancode && !(key == Key::Return && (event.key.mod & SDL_KMOD_ALT) != 0)) NotePress(key);
        });
    }
    if (scancode == SDL_SCANCODE_ESCAPE) CaptureMouse(false);
    if (isFirst && ((scancode == SDL_SCANCODE_F11 && isPlain) || (scancode == SDL_SCANCODE_RETURN && (event.key.mod & SDL_KMOD_ALT) != 0))) {
        SetFullscreen(!m_IsFullscreen);
    }
    if (isFirst && scancode == SDL_SCANCODE_F9 && isPlain) {
        if (m_Client.togglePanel) m_Client.togglePanel();
    } else if (isFirst && scancode == SDL_SCANCODE_F10 && isPlain) {
        if (m_Client.toggleMonitor) m_Client.toggleMonitor();
    } else {
        SendPanel(PanelEvent::Kind::Key, event);
    }
}

void Window::OnMouseMotion(const SDL_Event& event) {
    if (!m_IsMouseCaptured.load(std::memory_order_relaxed)) {
        SendPanel(PanelEvent::Kind::Motion, event);
        return;
    }
    m_MouseRestX += event.motion.xrel;
    m_MouseRestY += event.motion.yrel;
    const int32_t x = static_cast<int32_t>(m_MouseRestX), y = static_cast<int32_t>(m_MouseRestY);
    m_MouseRestX -= static_cast<float>(x);
    m_MouseRestY -= static_cast<float>(y);
    ReturnMouse(x, y);
}

/// While the panel is open (the game stands still) the mouse and the keys are its
void Window::SendPanel(PanelEvent::Kind kind, const SDL_Event& event) {
    if (!IsPanelOpen() || !m_Client.sendPanel) return;
    PanelEvent out{};
    out.kind = kind;
    switch (event.type) {
        case SDL_EVENT_MOUSE_MOTION:
            out.x = event.motion.x;
            out.y = event.motion.y;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            out.x = event.button.x;
            out.y = event.button.y;
            out.button = event.button.button;
            out.isDown = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            out.wheel = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
            break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            out.scancode = event.key.scancode;
            out.modifiers = event.key.mod;
            out.isDown = event.type == SDL_EVENT_KEY_DOWN;
            break;
        case SDL_EVENT_TEXT_INPUT: std::snprintf(out.text, sizeof(out.text), "%s", event.text.text ? event.text.text : ""); break;
        default: break;
    }
    // (from the window's units to its pixels)
    int width = 0, height = 0, pixelWidth = 0, pixelHeight = 0;
    SDL_GetWindowSize(m_pWindow, &width, &height);
    GetPixelSize(&pixelWidth, &pixelHeight);
    if (width > 0 && pixelWidth > 0) out.x = out.x * static_cast<float>(pixelWidth) / static_cast<float>(width);
    if (height > 0 && pixelHeight > 0) out.y = out.y * static_cast<float>(pixelHeight) / static_cast<float>(height);
    m_Client.sendPanel(out);
}

/// The panel opened or closed: by F9, or by itself
void Window::UpdatePanel() {
    const bool isOpen = m_Client.isPanelOpen && m_Client.isPanelOpen();
    if (isOpen == IsPanelOpen()) return;
    m_IsPanelOpen.store(isOpen, std::memory_order_relaxed);
    ForgetPresses();
    if (isOpen) {
        CaptureMouse(false);
        SDL_StartTextInput(m_pWindow);
    } else {
        SDL_StopTextInput(m_pWindow);
    }
}

void Window::NotePress(Key key) {
    if (m_IsFocused.load(std::memory_order_relaxed) && !IsPanelOpen()) m_Presses[static_cast<uint8_t>(key)].store(1, std::memory_order_relaxed);
}
void Window::ForgetPresses() {
    for (std::atomic<uint8_t>& press : m_Presses) press.store(0, std::memory_order_relaxed);
}
void Window::TakePresses(std::span<uint8_t, kKeys> out) {
    for (size_t i = 0; i < out.size(); ++i) out[i] = m_Presses[i].load(std::memory_order_relaxed) != 0 ? m_Presses[i].exchange(0, std::memory_order_relaxed) : uint8_t{0};
}

void Window::UpdateKeys() {
    uint8_t held[kKeys] = {};
    int count = 0;
    const bool* pScancodes = SDL_GetKeyboardState(&count);
    if (pScancodes && m_IsFocused.load(std::memory_order_relaxed)) {
        ForEachKey([&](int scancode, Key key) {
            if (scancode < count && pScancodes[scancode]) held[static_cast<uint8_t>(key)] = 1;
        });
        const SDL_MouseButtonFlags buttons = SDL_GetMouseState(nullptr, nullptr);
        for (int i = 0; i < kMouseButtonCount; ++i) held[static_cast<uint8_t>(kMouseButtons[i])] = (buttons & SDL_BUTTON_MASK(i + 1)) != 0;
    }
    for (int i = 0; i < kKeys; ++i) m_Keys[i].store(held[i], std::memory_order_relaxed);
}

/// (SDL's display calls belong on this thread: the others read what it found)
void Window::UpdateRefresh() {
    const SDL_DisplayID display = SDL_GetDisplayForWindow(m_pWindow);
    const SDL_DisplayMode* pMode = display != 0 ? SDL_GetCurrentDisplayMode(display) : nullptr;
    const float hz = pMode ? pMode->refresh_rate : 0;
    m_RefreshMhz.store(hz > 1 && hz < 1000 ? static_cast<int>(hz * 1000 + 0.5f) : 0, std::memory_order_relaxed);
}

void Window::CaptureMouse(bool isCaptured) {
    if (isCaptured == m_IsMouseCaptured.load(std::memory_order_relaxed)) return;
    m_IsMouseCaptured.store(isCaptured, std::memory_order_relaxed);
    m_MouseX.store(0, std::memory_order_seq_cst);
    m_MouseY.store(0, std::memory_order_seq_cst);
    SDL_SetWindowRelativeMouseMode(m_pWindow, isCaptured);
}

void Window::SetFullscreen(bool isFullscreen) {
    if (isFullscreen == m_IsFullscreen) return;
    m_IsFullscreen = isFullscreen;
    SDL_SetWindowFullscreen(m_pWindow, isFullscreen);
    Log("display: %s", isFullscreen ? "fullscreen (F11 for a window)" : "windowed");
}

}  // namespace host::media
