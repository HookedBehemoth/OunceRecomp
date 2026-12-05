#include "agl/agl_GPUMemBlock.h"
#include "nn/gfx/gfx_MemoryPool.h"

namespace agl::detail {

// (a pool made by the game is flushed; the memory of any other is coherent)
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    if (!pPool->HasNvnMemoryPool()) return;
    nn::gfx::MemoryPool::FlushMappedRange(pPool->GetNvnMemoryPool(), offset, static_cast<u64>(size));
}

void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    if (!pPool->HasNvnMemoryPool()) return;
    nn::gfx::MemoryPool::InvalidateMappedRange(pPool->GetNvnMemoryPool(), offset, static_cast<u64>(size));
}

}  // namespace agl::detail
