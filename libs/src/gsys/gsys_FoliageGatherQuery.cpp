
#include "gsys/gsys_Foliage.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

FoliageSystem* FoliageSystem::s_pInstance = nullptr;

FoliageGatherSubmit FoliageSystem::PostGatherQuery(FoliageGatherQuery* pQuery) {
    for (FoliageCullContext* pContext : contexts) {
        return pContext->gatherQueries.PushBack(pQuery) ? FoliageGatherSubmit::Queued : FoliageGatherSubmit::Full;
    }
    return FoliageGatherSubmit::NoContext;
}

FoliageGatherSubmit FoliageGatherQuery::Submit() {
    nn::os::AtomicRef<u32> current(state);
    const auto busy = [](u32 seen) {
        if (seen == State_Queued) return FoliageGatherSubmit::Waiting;
        return seen == State_Done ? FoliageGatherSubmit::Done : FoliageGatherSubmit::Full;
    };
    u32 seen = State_Free;
    if (!current.compare_exchange_strong(seen, State_Queued)) return busy(seen);

    FoliageSystem* pSystem = FoliageSystem::s_pInstance;
    const FoliageGatherSubmit result = pSystem != nullptr ? pSystem->PostGatherQuery(this) : FoliageGatherSubmit::NoContext;
    if (result == FoliageGatherSubmit::Queued) return result;

    seen = State_Queued;
    return current.compare_exchange_strong(seen, State_Free) ? result : FoliageGatherSubmit::Full;
}

void FoliageGatherQuery::ReadBack() {
    s32 count;
    nn::util::CopyMemory(&count, GetCurrentBlock().GetMemberData(0), sizeof(count));
    resultCount = nn::util::Min(count, MaxResults);
    u32 seen = State_Queued;
    nn::os::AtomicRef<u32>(state).compare_exchange_strong(seen, State_Done);
}

void FoliageGatherQuery::Reset() {
    resultCount = 0;
    const auto resetBlock = [this] {
        const agl::ShaderStorageBlock& block = GetCurrentBlock();
        constexpr s32 kMaxElement = 3;
        const u32 stride = block.GetMemberStride(0) * sizeof(u32);
        u8* pCounters = block.GetMemberAddress(0);
        const u32 count = 0;
        const s32 max = MaxResults;
        nn::util::CopyMemory(pCounters, &count, sizeof(count));
        nn::util::CopyMemory(pCounters + kMaxElement * stride, &max, sizeof(max));
        block.FlushCurrentCopy();
    };
    resetBlock();
    if (bufferCount >= 2) {
        currentIndex = 1u - currentIndex;
        resetBlock();
    }
    u32 seen = State_Done;
    nn::os::AtomicRef<u32>(state).compare_exchange_strong(seen, State_Free);
}

}  // namespace gsys
