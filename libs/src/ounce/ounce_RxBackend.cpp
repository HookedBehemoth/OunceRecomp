/* The direct back end's start on the host's side (libs/include/vk/vk_api.h): the device, then the presents' target. The
   host calls the back end's other functions by name (rx_nvn.h, vk_list_api.h, gpu_cmd_api.h), and it calls the host's
   (libs/include/vk/host.h). */
#include "hos.h"
#include "renderer.h"
#include "vk_Options.h"
#include "vk_api.h"

#include <cstdio>
#include <cstdlib>

#include "ounce/ounce_RendererOptions.h"

namespace ounce {
namespace {

constexpr int FrameRateVsync = 3;   // (the setting's choice)

vk::PictureOptions ReadPictureOptions() {
    // (the settings' choices, in their order)
    constexpr float Anisotropies[] = {1, 2, 4, 8, 16}, MipBiases[] = {-1, -0.5f, 0, 0.5f, 1};
    return {.isVsync = setting_int(SET_FRAME_RATE) == FrameRateVsync,
            .minAnisotropy = Anisotropies[setting_int(SET_ANISOTROPIC_FILTERING)],
            .mipBias = MipBiases[setting_int(SET_TEXTURE_LOD_BIAS)]};
}

vk::RendererOptions ReadRendererOptions() {
    const char* pCompare = setting_str(SET_HR_COMPARE);
    return {.picture = ReadPictureOptions(),
            .shots = {.folder = setting_str(SET_SHOTS),
                      .interval = static_cast<int>(setting_int(SET_SHOT_EVERY)),
                      .origin = static_cast<vk::ShotOrigin>(setting_int(SET_SHOTS_FROM)),
                      .flickerFrom = setting_int(SET_FLICKER_FROM),
                      .flickerPresents = setting_int(SET_FLICKER_PRESENTS)},
            .compare = {.frame = *pCompare != '\0' ? std::atoll(pCompare) : -1, .interval = setting_int(SET_HR_COMPARE_EVERY)},
            .statsAfterSeconds = setting_int(SET_STATS_AFTER),
            .shaderDumpFolder = setting_str(SET_SHADER_DUMP)};
}

}  // namespace

void UpdatePictureOptions() { vk::SetPictureOptions(ReadPictureOptions()); }

}  // namespace ounce

extern "C" {

int rx_start(int window) {
    vk::SetOptions(ounce::ReadRendererOptions());
    if (!renderer_init()) hos_fatal(nullptr, "rx: the direct back end made no device");
    int w = 0, h = 0;
    if (!window && std::sscanf(setting_str(SET_WINDOW_SIZE), "%dx%d", &w, &h) == 2 && w >= 64 && h >= 64) renderer_resize(w, h);
    if (!renderer_start(window)) hos_fatal(nullptr, "rx: the direct back end did not start");
    return 1;
}

}  // extern "C"
