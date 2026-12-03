#include "agl/agl_GPUMemBlock.h"
#include "nvn/nvn_Procs.h"

namespace agl::detail {

// (a pool made by the game is flushed; the memory of any other is coherent)
void FlushMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    const nvn::Procs& nvn = nvn::GetProcs();
    if (nvn.MemoryPoolFlushMappedRange == nullptr || !pPool->HasNvnMemoryPool()) return;
    nvn.MemoryPoolFlushMappedRange(pPool->GetNvnMemoryPool(), offset, static_cast<u64>(size));
}

void InvalidateMappedRange(MemoryPool* pPool, s64 offset, s64 size) {
    const nvn::Procs& nvn = nvn::GetProcs();
    if (nvn.MemoryPoolInvalidateMappedRange == nullptr || !pPool->HasNvnMemoryPool()) return;
    nvn.MemoryPoolInvalidateMappedRange(pPool->GetNvnMemoryPool(), offset, static_cast<u64>(size));
}

}  // namespace agl::detail
