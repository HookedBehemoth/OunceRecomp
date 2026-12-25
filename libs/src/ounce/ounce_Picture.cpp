#include "ounce/ounce_Picture.h"

#include <algorithm>
#include <cstdint>

#include "host/host_Log.h"
#include "host/host_Settings.h"
#include "nn/util/util_BitUtil.h"
#include "ounce/ounce_SettingKeys.h"

// runtime/hos_main.c: 0 with the Output resolution's own size
extern "C" volatile uint64_t hos_wide_out;

namespace ounce {

namespace {

struct Output {
    const char* pName;
    OutputSize size;
    bool isOwn;
};
/// output_res's choices
constexpr Output kOutputs[] = {{"2048x1152 (the game's)", {2560, 1440}, false}, {"2560x1440", {2560, 1440}, true}, {"3840x2160", {3840, 2160}, true},
                               {"1920x1080", {1920, 1080}, true}, {"5120x1440", {5120, 1440}, true}};

const Output& GetOutput() {
    static const Output& s_Output = [] -> const Output& {
        const host::Settings& settings = host::GetSettings();
        const Output& output = kOutputs[settings.Get(setting::HANDHELD) ? 0 : settings.Get(setting::OUTPUT_RES)];
        host::Log("oe: output resolution %s", output.pName);
        return output;
    }();
    return s_Output;
}

}  // namespace

u64 BootPictureSize() {
    const u64 chosen = hos_wide_out;
    const OutputSize output = GetOutputSize();
    return chosen != 0 ? chosen : u64{output.height} << 32 | output.width;
}

OutputSize GetOutputSize() { return GetOutput().size; }
bool HasOwnOutputSize() { return GetOutput().isOwn; }

u64 GetRenderTargetPoolSize(u64 shipped, OutputSize output, u64 widePicture, u64 askedMb) {
    constexpr u64 kMb = 1 << 20, kLeast = 512 * kMb, kShippedPixels = 2560 * 1440, kMostPixels = 3840 * 2160;
    if (askedMb != 0) return askedMb * kMb;
    const u64 pixels = std::min(std::max(u64{output.width} * output.height, (widePicture >> 32) * (widePicture & 0xFFFFFFFF)), kMostPixels);
    const u64 scaled = pixels > kShippedPixels ? nn::util::AlignUp(shipped * pixels / kShippedPixels, kMb) : shipped;
    return std::max(scaled, kLeast);
}

}  // namespace ounce

extern "C" {

// (runtime/hos_main.c, games/oot/patches/oot_probes.c)
uint32_t hos_output_size(int height) {
    const ounce::OutputSize size = ounce::GetOutputSize();
    return height != 0 ? size.height : size.width;
}
/// An Output resolution was chosen: the frame does not follow the window
int hos_output_res_set(void) { return host::GetSettings().IsGiven(ounce::setting::OUTPUT_RES.index); }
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
