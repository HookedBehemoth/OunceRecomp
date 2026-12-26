#include "ounce/ounce_Picture.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>

#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "host/media/host_Window.h"
#include "nn/util/util_BitUtil.h"
#include "ounce/ounce_SettingKeys.h"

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

/// "<w>x<h>"; 0 x 0: it is none
PixelSize ReadSize(const char* pText) {
    int width, height;
    if (std::sscanf(pText, "%dx%d", &width, &height) != 2 || width <= 0 || height <= 0) return {};
    return {static_cast<u32>(width), static_cast<u32>(height)};
}

constinit float s_Aspect = 0;
constinit PixelSize s_BootWindow{}, s_WidePicture{}, s_WideScene{};   // (the boot's: they stay)
constinit std::atomic<float> s_FrameRatio{0};
constinit std::atomic<PixelSize> s_WindowFrame{};
constinit std::atomic<bool> s_IsFrameResized{false};

void SetWindowFrame(PixelSize window) {
    const double ratio = GetRatio(window);
    PixelSize frame = window;
    if (IsTooLarge(frame)) frame.height = static_cast<u32>(std::sqrt(kMostPixels / ratio)), frame.width = static_cast<u32>(frame.height * ratio);
    if (frame.width > s_WidePicture.width) frame = {s_WidePicture.width, static_cast<u32>(s_WidePicture.width / ratio)};
    if (frame.height > s_WidePicture.height) frame = {static_cast<u32>(s_WidePicture.height * ratio), s_WidePicture.height};
    frame.width &= ~7u, frame.height &= ~7u;
    const FrameShape shape = FrameShape::For(static_cast<float>(frame.width) / static_cast<float>(frame.height));
    s_FrameRatio.store(shape.ratio, std::memory_order_relaxed);
    s_WindowFrame.store(frame);
    s_IsFrameResized.store(true, std::memory_order_release);
    host::Log("frame: %ux%u, camera ratio %.4f, HUD and movies in the middle %.1f%%", frame.width, frame.height, static_cast<double>(shape.ratio),
              static_cast<double>(shape.squeeze) * 100);
}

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

    const double ratio = GetRatio(window);
    const bool followsWindow = !settings.IsGiven(setting::OUTPUT_RES.index);
    const PictureShape shape = followsWindow ? PictureShape::ForWindow(window, screen) : PictureShape::ForScreen(ratio, GetOutputSize().height);
    if (shape.picture.width == 0) {
        if (ratio > 1) host::Log("boot: widescreen: a %.4f screen is 16:9: the game's own picture", ratio);
        return;
    }
    s_WidePicture = shape.picture;
    s_WideScene = shape.scene;
    if (followsWindow) {
        s_Aspect = static_cast<float>(ratio);
        SetWindowFrame(window);
        host::Log("boot: the frame follows the window: picture %ux%u", shape.picture.width, shape.picture.height);
        return;
    }
    s_FrameRatio.store(shape.ratio, std::memory_order_relaxed);
    s_Aspect = shape.ratio;
    host::Log("boot: widescreen: picture %ux%u, scene %ux%u, camera ratio %.4f, HUD and movies in the middle %.1f%%", shape.picture.width, shape.picture.height, shape.scene.width,
              shape.scene.height, static_cast<double>(shape.ratio), static_cast<double>(shape.squeeze) * 100);
}
float GetPictureAspect() { return s_Aspect; }
PixelSize GetBootWindowSize() { return s_BootWindow; }

PixelSize GetBootPictureSize() { return s_WidePicture.width != 0 ? s_WidePicture : GetOutputSize(); }
PixelSize GetWidePicture() { return s_WidePicture; }
PixelSize GetWideScene() { return s_WideScene; }

FrameShape FrameShape::For(float ratio) {
    if (ratio <= 0) return {};
    const auto squeeze = static_cast<float>(std::min(1.0, kGameRatio / ratio));
    return {ratio, squeeze, (1.0f - squeeze) / 2.0f};
}
FrameShape GetFrameShape() { return FrameShape::For(s_FrameRatio.load(std::memory_order_relaxed)); }
f32 GetCameraRatio(f32 ratio) {
    const f32 frame = GetFrameShape().ratio;
    return frame > 0 && std::abs(ratio - 16.0f / 9.0f) <= 0.01f ? frame : ratio;
}
f32 GetCameraFovy(f32 fovy) {
    constexpr f32 kScales[] = {0.8f, 0.9f, 1.0f, 1.1f, 1.2f, 1.3f, 1.4f};   // (the setting's choices)
    constexpr f32 kWidest = 3.0f;
    const f32 scale = kScales[host::GetSettings().Get(setting::FIELD_OF_VIEW)];
    return scale == 1.0f ? fovy : std::min(2.0f * std::atan(std::tan(fovy * 0.5f) * scale), kWidest);
}
PixelSize GetWindowFrameSize() { return s_WindowFrame.load(std::memory_order_relaxed); }
PixelSize GetFrameSize() {
    const PixelSize frame = GetWindowFrameSize();
    return frame.width != 0 ? frame : GetBootPictureSize();
}
void ResizeFrame(PixelSize window) {
    constexpr u32 kLeast = 64;
    if (GetWindowFrameSize().width != 0 && window.width >= kLeast && window.height >= kLeast) SetWindowFrame(window);
}
bool TakeFrameResize() { return s_IsFrameResized.exchange(false, std::memory_order_acquire); }

void FitSavePicture(float ratio, s32* pX, s32* pY, u32* pWidth, u32* pHeight) {
    constexpr PixelSize kTexture{543, 306};
    constexpr auto kShape = static_cast<float>(kGameRatio);
    if (ratio <= 0 || *pX != 0 || *pY != 0 || *pWidth != kTexture.width || *pHeight != kTexture.height) return;
    const auto grow = [](u32 size, float share, s32* pStart, u32* pSize) {
        const auto grown = static_cast<s32>(static_cast<float>(size) * share + 0.5f);
        *pStart = (static_cast<s32>(size) - grown) / 2;
        *pSize = static_cast<u32>(grown);
    };
    if (ratio > kShape) {
        grow(kTexture.width, ratio / kShape, pX, pWidth);
    } else {
        grow(kTexture.height, kShape / ratio, pY, pHeight);
    }
}

PixelSize GetOutputSize() { return GetOutput().size; }
bool HasOwnOutputSize() { return GetOutput().isOwn; }

u64 GetRenderTargetPoolSize(u64 shipped, PixelSize output, PixelSize widePicture) {
    constexpr u64 kMb = 1 << 20, kLeast = 512 * kMb, kShippedPixels = 2560 * 1440;
    const u64 pixels = std::min(std::max(u64{output.width} * output.height, u64{widePicture.width} * widePicture.height), static_cast<u64>(kMostPixels));
    const u64 scaled = pixels > kShippedPixels ? nn::util::AlignUp(shipped * pixels / kShippedPixels, kMb) : shipped;
    return std::max(scaled, kLeast);
}

}  // namespace ounce
