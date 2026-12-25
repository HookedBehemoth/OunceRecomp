#include "vk_texture_log.h"

#include <cinttypes>
#include <cstdio>

#include "host.h"
#include "host/host_Log.h"
#include "ounce/ounce_Settings.h"
#include "rx_nvn.h"   // (texwatch)
#include "vk_address_map.h"

extern "C" volatile int64_t hos_present_count;

namespace hsd {
namespace {

/// A setting <w>x<h>: textures of that size
struct SizeFilter {
    explicit SizeFilter(setting_id setting) : on(std::sscanf(setting_str(setting), "%" SCNu32 "x%" SCNu32, &width, &height) == 2) {}
    bool takes(const vk::Texture& t) const { return on && t.GetShape().width == width && t.GetShape().height == height; }

    uint32_t width = 0, height = 0;
    bool on;
};

bool is_logged(const vk::Texture& t) {
    static const SizeFilter filter(SET_NVN_LOG_TEX);
    return filter.takes(t);
}

using Hex = unsigned long long;

texwatch_texture to_texwatch(const vk::Texture& t) {
    const vk::TextureShape& d = t.GetShape();
    return {t.GetSerial(), t.GetGpuAddress(), t.GetStorageSize(), d.width, d.height, d.depth, d.levels, (uint32_t)d.format, (uint32_t)d.target,
            (uint32_t)d.flags, vk::IsLinear(d) ? vk::GetLinearStride(d) : 0};
}

}  // namespace

void log_texture_made(const vk::Texture& t, const char* maker) {
    static const bool all = setting_bool(SET_NVN_LOG_OBJECTS);
    const texwatch_texture watched = to_texwatch(t);
    texwatch_created(&watched, maker);
    if (all || is_logged(t)) {
        host::Log("nvn: texture %p made by %s: %ux%ux%u levels %u format %#x target %d flags %#x at %#llx size %#llx, serial %llu, present %lld",
                  static_cast<const void*>(&t), maker, t.GetShape().width, t.GetShape().height, t.GetShape().depth, t.GetShape().levels, (int)t.GetFormat(), (int)t.GetTarget(), (int)t.GetFlags(),
                  static_cast<Hex>(t.GetGpuAddress()), static_cast<Hex>(t.GetStorageSize()), static_cast<Hex>(t.GetSerial()), static_cast<long long>(hos_present_count));
    }
}

void log_texture_moved(const vk::Texture& from, const vk::Texture& to) {
    const texwatch_texture old = to_texwatch(from), moved = to_texwatch(to);
    texwatch_released(&old);
    texwatch_created(&moved, "a move of its storage");
    if (is_logged(to)) {
        host::Log("nvn: texture %p moved: %ux%u from %#llx to %#llx, serial %llu, present %lld", static_cast<const void*>(&to), to.GetShape().width, to.GetShape().height,
                  static_cast<Hex>(from.GetGpuAddress()), static_cast<Hex>(to.GetGpuAddress()), static_cast<Hex>(to.GetSerial()), static_cast<long long>(hos_present_count));
    }
}

void log_texture_ended(const vk::Texture& t) {
    if (is_logged(t)) {
        host::Log("nvn: texture %p ended: %ux%u at %#llx, serial %llu, present %lld", static_cast<const void*>(&t), t.GetShape().width, t.GetShape().height,
                  static_cast<Hex>(t.GetGpuAddress()), static_cast<Hex>(t.GetSerial()), static_cast<long long>(hos_present_count));
    }
    const texwatch_texture watched = to_texwatch(t);
    texwatch_released(&watched);
}

}  // namespace hsd
