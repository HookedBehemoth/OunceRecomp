/* The direct back end's start on the host's side (renderer/api/vk_api.h): the device, then the presents' target. The
   host calls the back end's other functions by name (rx_nvn.h, vk_list_api.h, gpu_cmd_api.h), and it calls the host's
   (renderer/api/host.h). */
#include "hos.h"
#include "renderer.h"
#include "vk_api.h"

#include <cstdio>

namespace {

void PrecompileProgress(int done, int of, int made, int kept, int failed) {
    std::printf("@@shaders %d %d %d %d %d\n", done, of, made, kept, failed);
    std::fflush(stdout);
}

}  // namespace

extern "C" {

int rx_start(int window) {
    if (*setting_str(SET_SHOTS)) gpu_shots(setting_str(SET_SHOTS), static_cast<int>(setting_int(SET_SHOT_EVERY)));
    if (!mkwvk_init()) hos_fatal(nullptr, "rx: the direct back end made no device");
    int w = 0, h = 0;
    if (!window && std::sscanf(setting_str(SET_WINDOW_SIZE), "%dx%d", &w, &h) == 2 && w >= 64 && h >= 64) mkwvk_resize(w, h);
    if (!mkwvk_start(window)) hos_fatal(nullptr, "rx: the direct back end did not start");
    return 1;
}

int rx_precompile(void) { return mkwvk_precompile(PrecompileProgress); }

}  // extern "C"
