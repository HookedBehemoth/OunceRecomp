#pragma once

#include <atomic>
#include <cstdint>
#include <span>

#include "host/host_Mutex.h"
#include "host/media/host_Keys.h"

struct SDL_Window;
struct VkInstance_T;
struct VkSurfaceKHR_T;
union SDL_Event;

namespace host::media {

/// The mouse and the keys for the panel over the picture, while it is open. x, y: the cursor in the window's pixels
struct PanelEvent {
    enum class Kind { Motion, Button, Wheel, Key, Text, Leave };

    Kind kind;
    float x, y;
    float wheel;       ///< notches, away from the player positive
    int button;        ///< 1 left, 2 middle, 3 right
    bool isDown;
    int scancode;      ///< SDL's (USB HID usage)
    uint16_t modifiers;   ///< SDL's bits
    char text[32];     ///< what was typed, UTF-8
};

/// What the window's user does (boot fills it before the window opens). Each may be null
struct WindowClient {
    const char* pName = "";    ///< the window's title without a title.txt, and the app's name
    const char* pAppId = "";   ///< what the desktop finds the menu entry by: its icon and its name

    /// The picture's width over its height when a setting names one, else 0: the window's shape
    float (*getAspect)() = nullptr;
    /// The renderer started, on the thread that calls Window::Start: into the window, or without one
    void (*start)(bool hasWindow) = nullptr;
    /// The window has a new size, in pixels: at once, on the window's thread
    void (*resize)(int width, int height) = nullptr;
    /// A new size that no other followed for a while: on the thread that calls Window::OnPresented
    void (*settle)(int width, int height) = nullptr;
    /// F9, and the panel it opens
    void (*togglePanel)() = nullptr;
    /// F10: the resource panel. The game does not stand still
    void (*toggleMonitor)() = nullptr;
    bool (*isPanelOpen)() = nullptr;
    void (*sendPanel)(const PanelEvent& event) = nullptr;
};

/// The game's window, on the process's main thread, as SDL wants it. The game's thread starts the renderer (Start) before
/// any of the game runs, once the main thread has made the window, which answers its events meanwhile (Run).
///
/// F11 and Alt+Enter: fullscreen. A click captures the mouse (relative motion), Escape or losing the focus releases it.
class Window {
public:
    enum class OpenResult { Ready, Headless, Failed };
    static constexpr int kKeys = 256;   ///< (Key's numbers)

    constexpr Window() = default;
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void SetClient(const WindowClient& client) { m_Client = client; }

    /// The main thread, before the game: SDL's video, the screen's size
    OpenResult Open();
    /// The game's thread: the renderer started, in the window or without one
    void Start();
    /// The main thread, until the process ends: the window once Start asks for it, then its events
    [[noreturn]] void Run();

    /// After each present: a size that has settled goes to the client. SDL sends sizes all through a drag and nothing at its
    /// end, so one settles once none followed for 250 ms; until then the old picture is fitted into the window
    void OnPresented();
    void NoteSize(int width, int height);

    // The renderer's
    bool CreateSurface(VkInstance_T* pInstance, VkSurfaceKHR_T** ppOut);
    void GetPixelSize(int* pWidth, int* pHeight) const;

    // The input's and the menus'
    bool IsKeyDown(Key key) const { return m_Keys[static_cast<uint8_t>(key)].load(std::memory_order_relaxed); }
    /// The keys and mouse buttons that were pressed since the last call, also those let go again: a tap between two reads of the
    /// game. Not the panel's, not another window's, and not the click that captures the mouse
    void TakePresses(std::span<uint8_t, kKeys> out);
    bool IsFocused() const { return m_IsFocused.load(std::memory_order_relaxed); }
    /// The panel over the picture: the game stands still
    bool IsPanelOpen() const { return m_IsPanelOpen.load(std::memory_order_relaxed); }
    /// SDL's event queue is this window's thread's: nobody else may pump it
    bool OwnsSdl() const { return m_OwnsSdl; }
    /// The desktop's; 0 x 0 without a window
    void GetScreenSize(int* pWidth, int* pHeight) const;
    /// The refresh rate of the window's display in mHz, without one the setting's; 0 when not known
    int GetRefreshMhz() const;
    /// The mouse's motion since the last call. True: it is captured
    bool TakeMouse(int32_t* pX, int32_t* pY);
    /// Motion taken and not used, for the next to take
    void ReturnMouse(int32_t x, int32_t y);

private:
    void Make();
    void WaitForRenderer();
    void Handle(const SDL_Event& event);
    void OnKeyDown(const SDL_Event& event);
    void OnMouseMotion(const SDL_Event& event);
    void OnResized();
    void SendPanel(PanelEvent::Kind kind, const SDL_Event& event);
    void UpdatePanel();
    void UpdateKeys();
    void NotePress(Key key);
    void ForgetPresses();
    void UpdateRefresh();
    void CaptureMouse(bool isCaptured);
    void SetFullscreen(bool isFullscreen);
    [[noreturn]] void Close(const char* pWhy, int code);

    WindowClient m_Client{};
    SDL_Window* m_pWindow = nullptr;
    bool m_OwnsSdl = false;
    bool m_IsFullscreen = false;
    std::atomic<bool> m_IsPanelOpen{false};   ///< the text input on and the mouse free

    std::atomic<bool> m_IsAskedFor{false};
    Event m_IsMade{EventReset::Manual};
    Event m_IsRendererUp{EventReset::Manual};

    std::atomic<uint8_t> m_Keys[kKeys]{};
    std::atomic<uint8_t> m_Presses[kKeys]{};
    std::atomic<bool> m_IsFocused{false};
    std::atomic<int> m_ScreenWidth{0}, m_ScreenHeight{0};
    std::atomic<int> m_RefreshMhz{0};

    std::atomic<int32_t> m_MouseX{0}, m_MouseY{0};
    std::atomic<bool> m_IsMouseCaptured{false};
    float m_MouseRestX = 0, m_MouseRestY = 0;   ///< motion comes in fractions of a pixel: what is left of the last

    std::atomic<uint64_t> m_NewSize{0};   ///< width | height << 32 of the last size not settled yet
    std::atomic<int64_t> m_NewSizeNs{0};
};

/// The process's
Window& GetWindow();

}  // namespace host::media
