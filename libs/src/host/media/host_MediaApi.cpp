// os.h's window and pads, and the two the renderer asks of the window (libs/include/vk/host.h)
#include "host/os.h"

#include "host/media/host_Gamepads.h"
#include "host/media/host_Sdl.h"
#include "host/media/host_Window.h"

using namespace host::media;

extern "C" {

void hos_sdl_message_box(const char* title, const char* text) { ShowErrorBox(title, text); }
const char* hos_sdl_error(void) { return GetSdlError(); }

int hos_display_init(void) {
    switch (GetWindow().Open()) {
        case Window::OpenResult::Ready: return 1;
        case Window::OpenResult::Headless: return 0;
        case Window::OpenResult::Failed: break;
    }
    return -1;
}
void hos_display_start(void) { GetWindow().Start(); }
void hos_display_loop(void) { GetWindow().Run(); }
int hos_display_refresh_mhz(void) { return GetWindow().GetRefreshMhz(); }
int hos_key_down(int vk) { return GetWindow().IsKeyDown(static_cast<Key>(vk & 255)); }
int hos_window_focused(void) { return GetWindow().IsFocused(); }
void hos_screen_size(int* width, int* height) { GetWindow().GetScreenSize(width, height); }
int hos_mouse_take(int32_t* dx, int32_t* dy) { return GetWindow().TakeMouse(dx, dy); }
void hos_mouse_give_back(int32_t dx, int32_t dy) { GetWindow().ReturnMouse(dx, dy); }
int hos_window_vulkan_surface(void* instance, void* surface_out) {
    return GetWindow().CreateSurface(static_cast<VkInstance_T*>(instance), static_cast<VkSurfaceKHR_T**>(surface_out));
}
void hos_window_pixel_size(int* width, int* height) { GetWindow().GetPixelSize(width, height); }

int hos_sdl_pads(uint64_t* buttons, int32_t stick[4]) {
    StickState sticks{{stick[0], stick[1], stick[2], stick[3]}};
    const int count = GetGamepads().Read(buttons, &sticks);
    for (int i = 0; i < 4; ++i) stick[i] = sticks.axes[i];
    return count;
}
void hos_sdl_pad_first_name(char* out, size_t cap) { GetGamepads().CopyFirstName(out, cap); }

}  // extern "C"
