// The renderer's start with the settings as they are, and the settings it takes while the game runs
#include "hos.h"
#include "vk_Options.h"
#include "vk_Renderer.h"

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
    return {.picture = ReadPictureOptions(),
            .shots = {.folder = setting_str(SET_SHOTS),
                      .interval = static_cast<int>(setting_int(SET_SHOT_EVERY)),
                      .origin = static_cast<vk::ShotOrigin>(setting_int(SET_SHOTS_FROM)),
                      .flickerFrom = setting_int(SET_FLICKER_FROM),
                      .flickerPresents = setting_int(SET_FLICKER_PRESENTS)}};
}

}  // namespace

void UpdatePictureOptions() { vk::SetPictureOptions(ReadPictureOptions()); }

void StartRenderer(bool isWindow) {
    vk::SetOptions(ReadRendererOptions());
    vk::CreateDevice();
    int width = 0, height = 0;
    if (!isWindow && std::sscanf(setting_str(SET_WINDOW_SIZE), "%dx%d", &width, &height) == 2 && width >= 64 && height >= 64) vk::ResizePresents(width, height);
    vk::StartPresents(isWindow);
}

}  // namespace ounce
