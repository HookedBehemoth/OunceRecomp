
#include "gsys/gsys_Foliage.h"
#include "nn/os/os_Atomic.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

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

    const FoliageGatherSubmit result = s_pFoliageSystem != nullptr ? s_pFoliageSystem->PostGatherQuery(this) : FoliageGatherSubmit::NoContext;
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

}  // namespace gsys
