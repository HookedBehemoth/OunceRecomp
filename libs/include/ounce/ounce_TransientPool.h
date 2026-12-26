#pragma once

#include "nn/types.h"

namespace vk {
class Texture;
}  // namespace vk

namespace ounce {

u64 TransientRangeSize(u64 poolSize);
void TransientPool(u64 begin, u64 end);
u64 TransientImageNeed(u32 target, u32 format, u32 samples, u32 width, u32 height, u32 depth, u32 levels, u64* pAlignment);
void TransientSlot(u64 address, u64 size);
void TransientOutside(const char* pName, u32 width, u32 height, u64 size);
void TargetGiven(const vk::Texture& texture, u64 address);

}  // namespace ounce
