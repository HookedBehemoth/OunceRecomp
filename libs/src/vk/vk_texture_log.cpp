#include "vk_texture_log.h"

#include <cinttypes>
#include <cstdio>
#include <cstdlib>

#include "host.h"
#include "host/host_Log.h"
#include "ounce/ounce_Settings.h"
#include "vk_address_map.h"

extern "C" volatile int64_t hos_present_count;

namespace hsd {
namespace {

/// A setting <w>x<h>: textures of that size
struct SizeFilter {
    explicit SizeFilter(setting_id setting) : on(std::sscanf(setting_str(setting), "%" SCNu32 "x%" SCNu32, &width, &height) == 2) {}
    bool takes(const nvn_tex& t) const { return on && t.d.width == width && t.d.height == height; }

    uint32_t width = 0, height = 0;
    bool on;
};

bool is_logged(const nvn_tex& t) {
    static const SizeFilter filter(SET_NVN_LOG_TEX);
    return filter.takes(t);
}

using Hex = unsigned long long;

/// Who writes the texture's storage: a page watch with call stacks, for writes that the pools' tracking misses
void watch_storage(const nvn_tex& t) {
    static const SizeFilter filter(SET_NVN_WATCH_TEX_SIZE);
    static const uint64_t at = std::strtoull(setting_str(SET_NVN_WATCH_TEX_AT), nullptr, 16);
    if (!filter.takes(t) && (at == 0 || t.gpu != at)) return;
    if (const uint8_t* bytes = nvn_gpu_host(t.gpu)) hos_watch_guest_writes(bytes, t.L.size);   // (null: a virtual pool's)
}

}  // namespace

void log_texture_made(const nvn_tex& t, const char* maker) {
    static const bool all = setting_bool(SET_NVN_LOG_OBJECTS);
    texwatch_created(&t, maker);
    watch_storage(t);
    if (all || is_logged(t)) {
        host::Log("nvn: texture %p made by %s: %ux%ux%u levels %u format %#x target %d flags %#x at %#llx size %#llx, serial %llu, present %lld",
                  static_cast<const void*>(&t), maker, t.d.width, t.d.height, t.d.depth, t.d.levels, t.d.format, t.d.target, t.d.flags,
                  static_cast<Hex>(t.gpu), static_cast<Hex>(t.L.size), static_cast<Hex>(t.serial), static_cast<long long>(hos_present_count));
    }
}

void log_texture_moved(const nvn_tex& from, const nvn_tex& to) {
    texwatch_released(&from);
    texwatch_created(&to, "a move of its storage");
    watch_storage(to);
    if (is_logged(to)) {
        host::Log("nvn: texture %p moved: %ux%u from %#llx to %#llx, serial %llu, present %lld", static_cast<const void*>(&to), to.d.width, to.d.height,
                  static_cast<Hex>(from.gpu), static_cast<Hex>(to.gpu), static_cast<Hex>(to.serial), static_cast<long long>(hos_present_count));
    }
}

void log_texture_ended(const nvn_tex& t) {
    if (is_logged(t)) {
        host::Log("nvn: texture %p ended: %ux%u at %#llx, serial %llu, present %lld", static_cast<const void*>(&t), t.d.width, t.d.height,
                  static_cast<Hex>(t.gpu), static_cast<Hex>(t.serial), static_cast<long long>(hos_present_count));
    }
    texwatch_released(&t);
}

}  // namespace hsd
