#include "ounce/ounce_TransientPool.h"

#include <cstdio>

#include "hos.h"
#include "renderer.h"
#include "gpu_object_api.h"
#include "ounce/ounce_Settings.h"
#include "vk_address_map.h"

namespace ounce {

u64 TransientRangeSize(u64 poolSize) {
    const u64 setting = static_cast<u64>(setting_int(SET_RT_SLOTS_MB)) << 20;
    constexpr u64 kLeast = 512ull << 20;
    const u64 size = setting ? setting : (poolSize * 2 > kLeast ? poolSize * 2 : kLeast);
    return size < vk::kVirtualTail ? size : vk::kVirtualTail;
}

u32 TransientPool(u64 begin, u64 end) {
    const int made = gpu_transient_pool(begin, end);
    hos_log("transient textures: libs places them at %#llx..%#llx%s",
            static_cast<unsigned long long>(begin), static_cast<unsigned long long>(end),
            made ? "" : ": the back end made no pool, they stay in the game's");
    return made != 0;
}

u64 TransientImageNeed(u32 target, u32 format, u32 samples, u32 width, u32 height, u32 depth, u32 levels, u64* pAlignment) {
    vk::TextureShape shape = {};
    shape.target = static_cast<nvn::TextureTarget>(target);
    shape.format = static_cast<nvn::Format>(format);
    shape.samples = samples != 0 ? static_cast<s32>(samples) : 1;
    shape.width = width;
    shape.height = height;
    shape.depth = depth;
    shape.levels = levels;
    return vk::MeasureImage(shape, pAlignment);
}

void TransientSlot(u64 address, u64 size) { gpu_transient_slot(address, size); }

void TransientOutside(const char* pName, u32 width, u32 height, u64 size) {
    char w[160];
    std::snprintf(w, sizeof w, "%.60s %ux%u, %llu KB", pName ? pName : "?", width, height,
                  static_cast<unsigned long long>(size >> 10));
    gpu_host_event("a transient target placed outside the slots", w);
}

void TargetGiven(const vk::Texture& texture, u64 address) {
    if (texture.IsInitialized() && texture.GetGpuAddress() == address) vk::TargetGiven(texture);
}

}  // namespace ounce
