// os.h's window, sound and pads, and the two the renderer asks of the window (libs/include/vk/host.h)
#include "host/os.h"

#include <algorithm>
#include <iterator>
#include <span>

#include "host/media/host_Gamepads.h"
#include "host/media/host_Sdl.h"
#include "host/media/host_Sound.h"
#include "host/media/host_Window.h"

using namespace host::media;

namespace {

static_assert(sizeof(HosMotionState) == sizeof(MotionState) && HOS_MOTION_HISTORY == kMotionHistory);

/// A C caller's pull and its argument, for the process's life
struct Pull {
    void (*pull)(void* user, uint8_t* out, int len);
    void* user;
};

Microphone* ToHost(os_microphone* mic) { return reinterpret_cast<Microphone*>(mic); }

}  // namespace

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

int hos_sdl_audio_open(int freq, int channels, int s16, void (*pull)(void* user, uint8_t* out, int len), void* user) {
    Pull* pPull = new Pull{pull, user};
    const auto source = [](void* pUser, std::span<uint8_t> out) {
        const Pull& p = *static_cast<const Pull*>(pUser);
        p.pull(p.user, out.data(), static_cast<int>(out.size()));
    };
    if (OpenSoundOutput(freq, channels, s16 ? SampleFormat::S16 : SampleFormat::Float, source, pPull)) return 1;
    delete pPull;
    return 0;
}
int hos_sdl_audio_channels(void) { return GetSoundOutputChannels(); }
os_microphone* hos_sdl_mic_open(int freq, int channels, uint16_t sdl_format) {
    Microphone microphone = Microphone::Open(freq, channels, sdl_format);
    return microphone ? reinterpret_cast<os_microphone*>(new Microphone(std::move(microphone))) : nullptr;
}
int hos_sdl_mic_available(os_microphone* mic) { return mic ? ToHost(mic)->GetAvailable() : 0; }
int hos_sdl_mic_read(os_microphone* mic, void* dst, int bytes) {
    return mic && bytes > 0 ? ToHost(mic)->Read({static_cast<std::byte*>(dst), static_cast<size_t>(bytes)}) : 0;
}
void hos_sdl_mic_close(os_microphone* mic) { delete ToHost(mic); }

int hos_sdl_pads(uint64_t* buttons, int32_t stick[4]) {
    StickState sticks{{stick[0], stick[1], stick[2], stick[3]}};
    const int count = GetGamepads().Read(buttons, &sticks);
    for (int i = 0; i < 4; ++i) stick[i] = sticks.axes[i];
    return count;
}
void hos_sdl_pad_first_name(char* out, size_t cap) { GetGamepads().CopyFirstName(out, cap); }
void hos_sdl_rumble(float low, float high) { GetGamepads().SetMotors(low, high); }
void hos_sdl_rumble_hd(int side, const float value[4]) {
    GetGamepads().SetVibration((side & 1) != 0 ? Gamepads::Side::Right : Gamepads::Side::Left, {value[0], value[1], value[2], value[3]});
}
int hos_sdl_motion_history(HosMotionSample* out, int max) {
    MotionSample samples[kMotionHistory];
    const int count = GetGamepads().ReadMotion(std::span(samples).first(static_cast<size_t>(max < 0 ? 0 : max < kMotionHistory ? max : kMotionHistory)));
    for (int i = 0; i < count; ++i) {
        const MotionState& state = samples[i].state;
        std::copy(std::begin(state.accel), std::end(state.accel), out[i].st.accel);
        std::copy(std::begin(state.gyro), std::end(state.gyro), out[i].st.gyro);
        std::copy(std::begin(state.rotation), std::end(state.rotation), out[i].st.rotation);
        std::copy(std::begin(state.direction), std::end(state.direction), out[i].st.direction);
        out[i].n = samples[i].number;
        out[i].dt_ns = samples[i].intervalNs;
    }
    return count;
}

}  // extern "C"
