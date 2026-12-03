#include "gsys/gsys_ModelViews.h"

namespace gsys {

// The pool's creation flags, and agl's flush and invalidate of the pool
u32 GetMemoryPoolFlags(const agl::detail::MemoryPool& pool) {
    return pool.GetNvnFlags();
}
void FlushMappedRange(const agl::detail::MemoryPool& pool, u64 offset, u64 size) {
    agl::detail::FlushMappedRange(const_cast<agl::detail::MemoryPool*>(&pool), static_cast<s64>(offset), static_cast<s64>(size));
}
void InvalidateMappedRange(const agl::detail::MemoryPool& pool, u64 offset, u64 size) {
    agl::detail::InvalidateMappedRange(const_cast<agl::detail::MemoryPool*>(&pool), static_cast<s64>(offset), static_cast<s64>(size));
}

}  // namespace gsys
