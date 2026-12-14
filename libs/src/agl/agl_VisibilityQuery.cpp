#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_OcclusionQuery.h"
#include "nn/util/util_Memory.h"

namespace agl {

u64 VisibilityQuery::ReadReport(u32 slot) const {
    constexpr u64 kReportSize = 0x20;
    constexpr u64 kCacheLineMask = 0x3f;
    const u64 offset = pQuery->reportOffset + slot * pQuery->slotsPerRow * kReportSize;
    auto* pPool = const_cast<detail::MemoryPool*>(pQuery->pMemory);
    if (pPool != nullptr && (pPool->GetNvnFlags() & nn::gfx::MemoryPoolProperty_CpuCached) != 0) {
        const u64 first = offset & ~kCacheLineMask;
        const u64 end = (offset + kReportSize + kCacheLineMask) & ~kCacheLineMask;
        detail::InvalidateMappedRange(pPool, static_cast<s64>(first), static_cast<s64>(end - first));
    }
    u64 count;
    const auto* pCpu = static_cast<const u8*>(pQuery->pReportMemory->GetMemoryPool()->GetCpuAddress());
    nn::util::CopyMemory(&count, pCpu + offset, sizeof(count));
    return count;
}

void VisibilityQuery::ReadResult() {
    sampleCount = NoResult;
    flags = (flags & ~(Flag::Arrived | Flag::Visible)) | Flag::Visible;
    for (u32 i = 0; i < 3; i++) {
        SlotState& slot = slots[i];
        switch (slot) {
        case SlotState::Free:
            break;
        case SlotState::Posted:
            slot = NN_UTIL_HAS_ANY(flags, Flag::Short) ? SlotState::Ready : SlotState::Waiting;
            break;
        case SlotState::Waiting:
            slot = SlotState::Ready;
            break;
        case SlotState::Ready:
            if (NN_UTIL_HAS_ANY(flags, Flag::Arrived)) break;   // (the next frame's)
            sampleCount = ReadReport(i);
            if (sampleCount == 0) flags = flags & ~Flag::Visible;
            flags = flags | Flag::Arrived;
            slot = SlotState::Free;
            break;
        }
    }
}

}  // namespace agl
