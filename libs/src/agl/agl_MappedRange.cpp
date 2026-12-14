#include "agl/agl_GPUMemBlock.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_MemoryPool.h"

namespace agl::detail {

namespace {

constexpr u64 kCacheLineMask = 0x3f;

bool IsCpuCached(NvnMemoryPoolObject* pNvnPool) {
    return NN_UTIL_HAS_ANY(nn::gfx::MemoryPool::GetFlags(pNvnPool), nn::gfx::NvnMemoryPoolFlags::CpuCached);
}

}  // namespace

// (a pool made by the game is flushed; the memory of any other is coherent)
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    if (!pPool->HasNvnMemoryPool()) return;
    nn::gfx::MemoryPool::FlushMappedRange(pPool->GetNvnMemoryPool(), offset, static_cast<u64>(size));
}

void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    if (!pPool->HasNvnMemoryPool()) return;
    nn::gfx::MemoryPool::InvalidateMappedRange(pPool->GetNvnMemoryPool(), offset, static_cast<u64>(size));
}

void FlushCpuCache(MemoryPool* pPool, u64 offset, u64 size) {
    if (pPool == nullptr) return;
    NvnMemoryPoolObject* pNvnPool = pPool->GetNvnMemoryPool();
    if (!IsCpuCached(pNvnPool)) return;
    const u64 first = offset & ~kCacheLineMask;
    nn::gfx::MemoryPool::FlushMappedRange(pNvnPool, static_cast<s64>(first),
                                          ((size + offset + kCacheLineMask) & ~kCacheLineMask) - first);
}

void InvalidateCpuCache(MemoryPool* pPool, u64 offset, u64 size) {
    if (pPool == nullptr) return;
    NvnMemoryPoolObject* pNvnPool = pPool->GetNvnMemoryPool();
    if (!IsCpuCached(pNvnPool)) return;
    const u64 first = offset & ~kCacheLineMask;
    nn::gfx::MemoryPool::InvalidateMappedRange(pNvnPool, static_cast<s64>(first),
                                               ((size + offset + kCacheLineMask) & ~kCacheLineMask) - first);
}

}  // namespace agl::detail

namespace agl {

void GPUMemAddress::FlushCpuCache(u64 size) const { detail::FlushCpuCache(pPool, offset, size); }

void GPUMemAddress::InvalidateCpuCache(u64 size) const { detail::InvalidateCpuCache(pPool, offset, size); }

}  // namespace agl
