// os.h's window and pads
#include "host/os.h"

#include "host/media/host_Sdl.h"
#include "host/media/host_Window.h"

using namespace host::media;

extern "C" {


int hos_display_refresh_mhz(void) { return GetWindow().GetRefreshMhz(); }
int hos_key_down(int vk) { return GetWindow().IsKeyDown(static_cast<Key>(vk & 255)); }
int hos_window_focused(void) { return GetWindow().IsFocused(); }
int hos_mouse_take(int32_t* dx, int32_t* dy) { return GetWindow().TakeMouse(dx, dy); }
void hos_mouse_give_back(int32_t dx, int32_t dy) { GetWindow().ReturnMouse(dx, dy); }

}  // extern "C"
