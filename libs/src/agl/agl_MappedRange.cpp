#include "agl/agl_GPUMemBlock.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_MemoryPool.h"

namespace agl::detail {

namespace {

constexpr u64 kCacheLineMask = 0x3f;

bool IsCpuCached(vk::MemoryPool* pNativePool) {
    return NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(pNativePool), nn::gfx::NvnMemoryPoolFlags::CpuCached);
}

}  // namespace

// (a pool made by the game is flushed; the memory of any other is coherent)
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    if (!pPool->HasNativePool()) return;
    nn::gfx::MemoryPool::FlushMappedRange(pPool->GetNativePool(), offset, static_cast<u64>(size));
}

void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    if (!pPool->HasNativePool()) return;
    nn::gfx::MemoryPool::InvalidateMappedRange(pPool->GetNativePool(), offset, static_cast<u64>(size));
}

void FlushCpuCache(MemoryPool* pPool, u64 offset, u64 size) {
    if (pPool == nullptr) return;
    vk::MemoryPool* pNativePool = pPool->GetNativePool();
    if (!IsCpuCached(pNativePool)) return;
    const u64 first = offset & ~kCacheLineMask;
    nn::gfx::MemoryPool::FlushMappedRange(pNativePool, static_cast<s64>(first),
                                          ((size + offset + kCacheLineMask) & ~kCacheLineMask) - first);
}

void InvalidateCpuCache(MemoryPool* pPool, u64 offset, u64 size) {
    if (pPool == nullptr) return;
    vk::MemoryPool* pNativePool = pPool->GetNativePool();
    if (!IsCpuCached(pNativePool)) return;
    const u64 first = offset & ~kCacheLineMask;
    nn::gfx::MemoryPool::InvalidateMappedRange(pNativePool, static_cast<s64>(first),
                                               ((size + offset + kCacheLineMask) & ~kCacheLineMask) - first);
}

}  // namespace agl::detail

namespace agl {

void GPUMemAddress::FlushCpuCache(u64 size) const { detail::FlushCpuCache(pPool, offset, size); }

void GPUMemAddress::InvalidateCpuCache(u64 size) const { detail::InvalidateCpuCache(pPool, offset, size); }

}  // namespace agl
