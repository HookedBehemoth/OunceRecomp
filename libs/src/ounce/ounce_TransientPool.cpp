#include "ounce/ounce_TransientPool.h"

#include "vk_Texture.h"
#include "vk_TransientPool.h"
#include "vk_address_map.h"

namespace ounce {

u64 TransientRangeSize(u64 poolSize) {
    constexpr u64 kLeast = 512ull << 20;
    const u64 size = poolSize * 2 > kLeast ? poolSize * 2 : kLeast;
    return size < vk::kVirtualTail ? size : vk::kVirtualTail;
}

void TransientPool(u64 begin, u64 end) { vk::SetTransientRange(begin, end); }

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

void TransientSlot(u64 address, u64 size) { vk::SetTransientPlace(address, size); }

void TargetGiven(const vk::Texture& texture, u64 address) {
    if (texture.IsInitialized() && texture.GetGpuAddress() == address) vk::TargetGiven(texture);
}

}  // namespace ounce
