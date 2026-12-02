#include <algorithm>
#include <atomic>

#include "gsys/gsys_Foliage.h"

namespace gsys {

FoliageSystem* FoliageSystem::s_pInstance = nullptr;

FoliageGatherQuery* FoliageGatherQueryQueue::Pop() {
    std::atomic_ref<u64> read(readPosition);
    u64 position = read.load();
    for (;;) {
        Slot& slot = GetSlot(position);
        std::atomic_ref<u64> sequence(slot.sequence);
        const u64 seen = sequence.load(std::memory_order_acquire);
        if (seen == position + 1) {
            if (!read.compare_exchange_strong(position, position + 1)) continue;
            while ((sequence.fetch_or(Sequence_Taking) & Sequence_Taking) != 0) {
                sequence.wait(sequence.load());
            }
            FoliageGatherQuery* pQuery = std::atomic_ref<FoliageGatherQuery*>(slot.pQuery).exchange(nullptr);
            sequence.store(position + static_cast<u64>(static_cast<s64>(capacity)), std::memory_order_release);
            sequence.notify_all();
            if (pQuery != nullptr) return pQuery;
            continue;
        }
        if (seen < position + 1) {
            if (std::atomic_ref<u64>(writePosition).load() == position) return nullptr;
            sequence.wait(seen);
        } else if ((seen & Sequence_Taking) != 0) {
            sequence.wait(seen);
        }
        position = read.load();
    }
}

bool FoliageGatherQueryQueue::PushBack(FoliageGatherQuery* pQuery) {
    if (pQuery == nullptr) return false;
    std::atomic_ref<u64> write(writePosition);
    u64 position = write.load();
    for (;;) {
        Slot& slot = GetSlot(position);
        std::atomic_ref<u64> sequence(slot.sequence);
        const u64 seen = sequence.load(std::memory_order_acquire);
        if (seen == position) {
            if (!write.compare_exchange_strong(position, position + 1)) continue;
            std::atomic_ref<FoliageGatherQuery*>(slot.pQuery).store(pQuery);
            sequence.store(position + 1, std::memory_order_release);
            sequence.notify_all();
            return true;
        }
        if (seen < position) {
            const u64 waiting = position - std::atomic_ref<u64>(readPosition).load();
            if (waiting >= static_cast<u64>(static_cast<s64>(capacity))) return false;
            sequence.wait(seen);
        } else if ((seen & Sequence_Taking) != 0) {
            sequence.wait(seen);
        }
        position = write.load();
    }
}

FoliageGatherSubmit FoliageSystem::PostGatherQuery(FoliageGatherQuery* pQuery) {
    for (FoliageCullContext* pContext : contexts) {
        return pContext->gatherQueries.PushBack(pQuery) ? FoliageGatherSubmit::Queued : FoliageGatherSubmit::Full;
    }
    return FoliageGatherSubmit::NoContext;
}

FoliageGatherSubmit FoliageGatherQuery::Submit() {
    std::atomic_ref<u32> current(state);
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
    resultCount = std::min(count, MaxResults);
    u32 seen = State_Queued;
    std::atomic_ref<u32>(state).compare_exchange_strong(seen, State_Done);
}

}  // namespace gsys
