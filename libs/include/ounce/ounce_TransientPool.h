#pragma once

#include "nn/gfx/gfx_PoolRole.h"
#include "nn/types.h"

namespace ounce {

u64 TransientRangeSize(u64 poolSize);
u64 VirtualPoolRange(const void* pNvnPool, u64* pSize);
u32 TransientPool(u64 begin, u64 end);
u64 TransientImageNeed(u32 target, u32 format, u32 samples, u32 width, u32 height, u32 depth, u32 levels, u64* pAlignment);
void TransientSlot(u64 address, u64 size);
void TransientOutside(const char* pName, u32 width, u32 height, u64 size);
void TargetGiven(const void* pNvnTexture, u64 address);
// A scope of pool roles
void BeginPoolRole(const nn::gfx::PoolMaker& maker);
void EndPoolRole();

}  // namespace ounce
