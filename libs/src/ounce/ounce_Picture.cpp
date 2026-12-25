#include "ounce/ounce_Picture.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "game_hooks.h"
#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/media/host_Window.h"
#include "nn/util/util_BitUtil.h"
#include "ounce/ounce_SettingKeys.h"

extern "C" {
// The widescreen patches in the game's code read these (games/oot/patches/oot_probes.c), and size a frame that follows the window by
// them. A size: the width, and the height above it; 0: the game's own 16:9
volatile uint64_t hos_wide_out, hos_wide_scene;
volatile float hos_wide_ratio, hos_wide_squeeze, hos_wide_margin;
// scene_native: the scene's base scale 1.0 instead of 0.8
volatile int hos_native_scene;
}

namespace ounce {

namespace {

struct Output {
    const char* pName;
    PixelSize size;
    bool isOwn;
};
/// output_res's choices
constexpr Output kOutputs[] = {{"2048x1152 (the game's)", {2560, 1440}, false}, {"2560x1440", {2560, 1440}, true}, {"3840x2160", {3840, 2160}, true},
                               {"1920x1080", {1920, 1080}, true}, {"5120x1440", {5120, 1440}, true}};

const Output& GetOutput() {
    static const Output& s_Output = []() -> const Output& {
        const host::Settings& settings = host::GetSettings();
        const Output& output = kOutputs[settings.Get(setting::HANDHELD) ? 0 : settings.Get(setting::OUTPUT_RES)];
        host::Log("oe: output resolution %s", output.pName);
        return output;
    }();
    return s_Output;
}

constexpr double kGameRatio = 16.0 / 9.0;
/// The most pixels of a picture. The game's render targets come from a pool that is made for them (GetRenderTargetPoolSize): 7680 x
/// 2160, for a 32:9 screen at the 4K output, had none that the game could reserve
constexpr double kMostPixels = 3840.0 * 2160.0;

constexpr u32 ToEights(double pixels) { return static_cast<u32>(pixels / 8) * 8; }
constexpr double GetRatio(PixelSize size) { return static_cast<double>(size.width) / size.height; }
/// A shape with the most pixels
PixelSize GetLargest(double ratio) {
    const u32 height = ToEights(std::sqrt(kMostPixels / ratio));
    return {ToEights(height * ratio), height};
}
bool IsTooLarge(PixelSize size) { return static_cast<double>(size.width) * size.height > kMostPixels; }
constexpr u64 ToWord(PixelSize size) { return u64{size.height} << 32 | size.width; }

/// "<w>x<h>"; 0 x 0: it is none
PixelSize ReadSize(const char* pText) {
    int width, height;
    if (std::sscanf(pText, "%dx%d", &width, &height) != 2 || width <= 0 || height <= 0) return {};
    return {static_cast<u32>(width), static_cast<u32>(height)};
}

constinit float s_Aspect = 0;
constinit PixelSize s_BootWindow{};

}  // namespace

PictureShape PictureShape::ForWindow(PixelSize window, PixelSize screen) {
    PixelSize picture{std::max({window.width, screen.width, 1920u}), std::max({window.height, screen.height, 1080u})};
    if (IsTooLarge(picture)) picture = GetLargest(GetRatio(picture));
    return {.picture = picture, .scene = {picture.width * 3 / 4, picture.height * 3 / 4}};
}
PictureShape PictureShape::ForScreen(double ratio, u32 height) {
    constexpr double kNarrowest = 5.0 / 4.0, kWidest = 32.0 / 9.0;
    if (ratio <= 1 || (ratio >= kGameRatio * 0.99 && ratio <= kGameRatio * 1.01)) return {};
    ratio = std::clamp(ratio, kNarrowest, kWidest);
    PixelSize picture{ToEights(height * ratio + 4), height};
    if (IsTooLarge(picture)) picture = GetLargest(ratio);
    const double made = GetRatio(picture);
    const auto squeeze = static_cast<float>(std::min(1.0, kGameRatio / made));
    return {.picture = picture, .scene = {ToEights(picture.width * 0.75 + 4), picture.height * 3 / 4}, .ratio = static_cast<float>(made), .squeeze = squeeze, .margin = (1 - squeeze) / 2};
}

void ChoosePicture() {
    const host::Settings& settings = host::GetSettings();
    int screenWidth = 0, screenHeight = 0;
    host::media::GetWindow().GetScreenSize(&screenWidth, &screenHeight);
    PixelSize screen{static_cast<u32>(screenWidth), static_cast<u32>(screenHeight)};
    if (screen.width == 0) screen = ReadSize(settings.Get(setting::SCREEN_SIZE));   // (without a window: one's to be like)
    // The window's: as asked for, or as host opens it, or the picture's without one
    constexpr u32 kLeast = 64, kOpenedHeight = 720;
    PixelSize window = ReadSize(settings.Get(setting::WINDOW_SIZE));
    if (window.width < kLeast || window.height < kLeast) {
        window = screen.height != 0 ? PixelSize{static_cast<u32>(kOpenedHeight * GetRatio(screen) + 0.5), kOpenedHeight} : PixelSize{1920, 1080};
    }
    s_BootWindow = window;
    hos_native_scene = settings.Get(setting::SCENE_NATIVE);
    if (hos_native_scene) host::Log("boot: scene_native: the scene's base scale 1.0 (the game's 0.8 otherwise)");

    const double asked = settings.Get(setting::ASPECT), ratio = asked > 0 ? asked : GetRatio(window);
    const bool followsWindow = asked <= 0 && !settings.IsGiven(setting::OUTPUT_RES.index);
    const PictureShape shape = followsWindow ? PictureShape::ForWindow(window, screen) : PictureShape::ForScreen(ratio, GetOutputSize().height);
    if (shape.picture.width == 0) {
        if (ratio > 1) host::Log("boot: widescreen: a %.4f screen is 16:9: the game's own picture", ratio);
        return;
    }
    hos_wide_out = ToWord(shape.picture);
    hos_wide_scene = ToWord(shape.scene);
    if (followsWindow) {
        s_Aspect = static_cast<float>(ratio);
        game_frame_size(window.width, window.height, 1);
        host::Log("boot: the frame follows the window: picture %ux%u", shape.picture.width, shape.picture.height);
        return;
    }
    hos_wide_ratio = shape.ratio;
    hos_wide_squeeze = shape.squeeze;
    hos_wide_margin = shape.margin;
    s_Aspect = shape.ratio;
    host::Log("boot: widescreen: picture %ux%u, scene %ux%u, camera ratio %.4f, HUD and movies in the middle %.1f%%", shape.picture.width, shape.picture.height, shape.scene.width,
              shape.scene.height, static_cast<double>(shape.ratio), static_cast<double>(shape.squeeze) * 100);
}
float GetPictureAspect() { return s_Aspect; }
PixelSize GetBootWindowSize() { return s_BootWindow; }

u64 BootPictureSize() {
    const u64 chosen = hos_wide_out;
    const PixelSize output = GetOutputSize();
    return chosen != 0 ? chosen : u64{output.height} << 32 | output.width;
}

PixelSize GetOutputSize() { return GetOutput().size; }
bool HasOwnOutputSize() { return GetOutput().isOwn; }

u64 GetRenderTargetPoolSize(u64 shipped, PixelSize output, u64 widePicture, u64 askedMb) {
    constexpr u64 kMb = 1 << 20, kLeast = 512 * kMb, kShippedPixels = 2560 * 1440;
    if (askedMb != 0) return askedMb * kMb;
    const u64 pixels = std::min(std::max(u64{output.width} * output.height, (widePicture >> 32) * (widePicture & 0xFFFFFFFF)), static_cast<u64>(kMostPixels));
    const u64 scaled = pixels > kShippedPixels ? nn::util::AlignUp(shipped * pixels / kShippedPixels, kMb) : shipped;
    return std::max(scaled, kLeast);
}

}  // namespace ounce

extern "C" {

// (games/oot/patches/oot_probes.c)
uint32_t hos_output_size(int height) {
    const ounce::PixelSize size = ounce::GetOutputSize();
    return height != 0 ? size.height : size.width;
}
uint64_t hos_rt_pool_size(uint64_t shipped) {
    const u64 size = ounce::GetRenderTargetPoolSize(shipped, ounce::GetOutputSize(), hos_wide_out, static_cast<u64>(host::GetSettings().Get(ounce::setting::RT_POOL_MB)));
    static const bool s_IsLogged = [&] {
        host::Log("applet: render target pool %llu MB (the game's %llu MB)", static_cast<unsigned long long>(size >> 20), static_cast<unsigned long long>(shipped >> 20));
        return true;
    }();
    static_cast<void>(s_IsLogged);
    return size;
}
}
