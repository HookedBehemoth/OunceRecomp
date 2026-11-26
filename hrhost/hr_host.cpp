// hr in the game's process (docs/graphics/hr-in-process.md): the renderer library (hr/) set up beside the game's own
// renderer: its own Vulkan device, the game's RomFS through hr's assets, the prepared texture store and hr's
// translation cache. It reads no game data and records nothing; what feeds it is decided later.
#include "hr_host.h"

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <string>

#include "hr/assets.h"
#include "hr/bfsha.h"
#include "hr/gpu.h"
#include "hr/translate.h"

#define HR_HOST_EXPORT extern "C" __attribute__((visibility("default")))

namespace {

hr_host_args g_args{};
std::atomic<int> g_state{0};   // (0 not started, 1 initialising, 2 up, -1 failed)
// (kept for the process's life: the run ends with _exit, as the game's renderer does, so nothing is torn down)
hr::Assets* g_assets = nullptr;
hr::Device* g_dev = nullptr;

void logf(const char* fmt, ...) {
    char line[1024];
    std::va_list a;
    va_start(a, fmt);
    std::vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    if (g_args.log) g_args.log(line);
}

int fail(const std::string& what, const std::string& why) {
    logf("hr host: %s: %s", what.c_str(), why.c_str());
    g_state = -1;
    return 1;
}

}  // namespace

HR_HOST_EXPORT int hr_host_init(const hr_host_args* args) {
    if (!args || args->size != sizeof(hr_host_args)) return 1;
    int expected = 0;
    if (!g_state.compare_exchange_strong(expected, 1)) return 1;
    g_args = *args;
    std::string error;
    g_assets = new hr::Assets;
    g_assets->cache_dir = g_args.cache ? g_args.cache : "";
    hr::set_translation_cache(g_assets->cache_dir.empty() ? std::string() : g_assets->cache_dir + "/spirv");
    if (!g_assets->open(g_args.romfs ? g_args.romfs : "", g_args.store ? g_args.store : "", error)) return fail("assets", error);
    // (the archive the model programs come from: read from the game's RomFS, kept decompressed in the cache)
    const hr::Bfsha* model = g_assets->archive("Model", error);
    if (!model) return fail("the Model shader archive", error);
    g_dev = new hr::Device;
    if (!g_dev->create({g_args.validate != 0}, error)) return fail("device", error);
    logf("hr host: up: device %s (Vulkan %u.%u), validation %s; RomFS %s; store %s, %u textures; the Model archive, %zu shading models; "
         "cache %s",
         g_dev->props.deviceName, VK_API_VERSION_MAJOR(g_dev->props.apiVersion), VK_API_VERSION_MINOR(g_dev->props.apiVersion),
         g_args.validate ? "on" : "off", g_args.romfs, g_args.store, g_assets->store.count(), model->models.size(),
         g_assets->cache_dir.c_str());
    g_state = 2;
    return 0;
}

HR_HOST_EXPORT void hr_host_status(int64_t present) {
    const int st = g_state.load();
    const bool up = st == 2;   // (the device's counters are written only by the validation callback once it is up)
    logf("hr host at present %lld: %s; validation: %u errors, %u warnings%s%s", (long long)present,
         up ? "up" : st == 1 ? "initialising" : st < 0 ? "failed" : "not started", up ? g_dev->validation_errors : 0,
         up ? g_dev->validation_warnings : 0, up && !g_dev->validation_last.empty() ? "; last: " : "",
         up ? g_dev->validation_last.c_str() : "");
}
