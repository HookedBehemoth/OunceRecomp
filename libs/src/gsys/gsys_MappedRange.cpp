#include "gsys/gsys_ModelViews.h"
#include "nn/gfx/gfx_MemoryPool.h"

namespace gsys {

// The NVN pool's flags as the game asks them (nvnMemoryPoolGetFlags), and agl's flush and invalidate of the pool
nn::gfx::NvnMemoryPoolFlags GetMemoryPoolFlags(const agl::detail::MemoryPool& pool) {
    return nn::gfx::MemoryPool::GetFlags(const_cast<agl::detail::MemoryPool&>(pool).GetNvnMemoryPool());
}
void FlushMappedRange(const agl::detail::MemoryPool& pool, u64 offset, u64 size) {
    agl::detail::FlushMappedRange(const_cast<agl::detail::MemoryPool*>(&pool), static_cast<s64>(offset), static_cast<s64>(size));
}
void InvalidateMappedRange(const agl::detail::MemoryPool& pool, u64 offset, u64 size) {
    agl::detail::InvalidateMappedRange(const_cast<agl::detail::MemoryPool*>(&pool), static_cast<s64>(offset), static_cast<s64>(size));
}

}  // namespace gsys
