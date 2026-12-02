// The pre-actors' renderer (actor_preactor_render_update): the placements collected, the types
// loaded, the collected placements sorted and grouped by type
#include "game/game_PreActorRenderer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <compare>
#include <cstring>
#include <functional>
#include <limits>

#include "sead/sead_PtrArray.h"

namespace game {

namespace {

constexpr f32 kFirst = std::numeric_limits<f32>::lowest();

/// The placement that decides a placement's load: the one it refers to, when it has one
ActorSlot& GetLoadSlot(ActorSlot& slot) {
    if (!IsEveryLoadByReference() && (slot.pInfo->flags & ActorInfo::Flag_LoadByReference) == 0) return slot;
    const ActorLinkTable& table = GetActorLinkTable();
    u32 index = slot.firstLink;
    while (index != ActorLink::None) {
        const ActorLink& link = table.pLinks[static_cast<s32>(index)];
        if (link.pTarget != nullptr && (link.pTarget->pInfo->flags & ActorInfo::Flag_StackedOnReference) != 0 &&
            std::strcmp(link.pName, "Reference") == 0) {
            return *link.pTarget;
        }
        index = link.next;
        if (index == ActorLink::None) break;
        if (table.pLinks[index < table.count ? index : 0].pSource != link.pSource) break;
    }
    return slot;
}

/// The placement that refers to this one
const ActorSlot* GetReferringSlot(const ActorSlot& slot) {
    const ActorLinkTable& table = GetActorLinkTable();
    u32 index = slot.firstLinkTo;
    while (index != ActorLink::None) {
        const ActorLink& link = table.pLinks[static_cast<s32>(index)];
        if (std::strcmp(link.pName, "Reference") == 0) return link.pSource;
        index = link.nextTo & ActorLink::None;
    }
    return nullptr;
}

bool IsDisplayed(const ActorSlot& slot) {
    return (slot.flags98 & ActorSlot::Flag98_DisplayMask) == ActorSlot::Flag98_DisplayValue;
}

/// The types sort by it, the lowest first.
f32 MakeLoadRank(const ActorInfo& info, f32 distance) {
    if ((info.flags & ActorInfo::Flag_LoadFirst) != 0) return kFirst;
    if ((info.flags & ActorInfo::Flag_LoadEarly) != 0) return distance > 0.0f ? -1.0f / distance : kFirst;
    return std::clamp(distance, 0.0f, std::numeric_limits<f32>::max());
}

/// False when the placement is marked as not to be displayed
bool MarkUsed(PreActorRenderInfo& info) {
    std::atomic_ref<s32> frames(info.unusedFrames);
    s32 old = frames.load();
    while (old >= 0) {
        if (frames.compare_exchange_weak(old, 0)) return true;
    }
    return false;
}

/// Sets the flag and pushes; the flag is cleared again when the queue has no room.
void PushOnce(PreActorTaskQueue<PreActorRenderInfo>& queue, PreActorRenderInfo& info, u32 flag) {
    std::atomic_ref<u32> flags(info.flags);
    if ((flags.load() & flag) != 0) return;
    flags.fetch_or(flag);
    if (queue.IsFull() || !queue.Push(&info)) flags.fetch_and(~flag);
}

}  // namespace

template <typename T>
bool PreActorTaskQueue<T>::Push(T* pItem) {
    if (pItem == nullptr) return false;
    std::atomic_ref<u64> position(tail);
    u64 index = position.load();
    for (;;) {
        Cell& cell = pCells[capacity != 0 ? (capacity - 1) & index : 0];
        std::atomic_ref<u64> sequence(cell.sequence);
        const u64 value = sequence.load();
        if (value == index) {
            if (!position.compare_exchange_strong(index, index + 1)) continue;
            cell.pItem = pItem;
            sequence.store(index + 1);
            sequence.notify_all();
            return true;
        }
        if (value < index) {
            if (index - std::atomic_ref<u64>(head).load() >= static_cast<u64>(static_cast<s32>(capacity))) return false;
            sequence.wait(value);
        }
        index = position.load();
    }
}

void PreActorSlotObserver::BeginFrame() {
    if (unk04 < unk00) {
        ++frame;
    } else {
        isStopped = 1;
    }
}

void PreActorRenderer::CollectSlots(ActorSlot* const* ppFrameSlots, s32 frameSlotCount, ActorJudge& judge,
                                    PreActorSlotObserver* pObserver) {
    slotCount = 0;
    loadCount = 0;
    std::fill_n(pTypeDistances, std::max(typeCount, 0), std::numeric_limits<f32>::infinity());
    if (pObserver != nullptr) pObserver->BeginFrame();

    for (s32 i = 0; i < frameSlotCount; ++i) {
        ActorSlot& slot = *ppFrameSlots[i];
        if ((slot.flags98 & ActorSlot::Flag98_PreActor) == 0 || slot.pRenderInfo == nullptr) continue;
        if ((slot.pRenderInfo->flags & PreActorRenderInfo::Flag_Drawable) == 0) continue;
        if ((slot.pRenderInfo->flags & PreActorRenderInfo::Flag_Loaded) == 0) JudgeTypeLoad(slot, judge);

        if ((slot.flags98 & ActorSlot::Flag98_CollectMask) != ActorSlot::Flag98_CollectValue) continue;
        if (slotCount >= slotCapacity || !MarkUsed(*slot.pRenderInfo)) continue;
        ppSlots[slotCount++] = &slot;

        if (pObserver == nullptr || !IsDisplayed(slot)) continue;
        if ((slot.pInfo->flags & ActorInfo::Flag_StackedOnReference) != 0) {
            const ActorSlot* pReferring = GetReferringSlot(slot);
            if (pReferring != nullptr) {
                if (!IsDisplayed(*pReferring)) continue;
                const PreActorRenderInfo* pInfo = pReferring->pRenderInfo;
                if (pInfo != nullptr && (pInfo->flags & PreActorRenderInfo::Flag_HidesReference) != 0 &&
                    ContainsSlot(*pReferring)) {
                    continue;
                }
            }
        }
        pObserver->Add(slot);
    }
    if (pObserver != nullptr) pObserver->Update();
}

void PreActorRenderer::JudgeTypeLoad(ActorSlot& slot, ActorJudge& judge) {
    ActorSlot& loadSlot = GetLoadSlot(slot);
    if (!judge.JudgeLoad(loadSlot)) return;
    const f32 rank = MakeLoadRank(*slot.pInfo, judge.GetLoadDistance(loadSlot));
    f32& lowest = pTypeDistances[GetTypeSlot(slot.pInfo->typeIndex)];
    if (!std::isinf(lowest)) {
        lowest = std::min(lowest, rank);
        return;
    }
    lowest = rank;
    if ((flags600 & Flag600_NoLoads) == 0 && loadCount < loadCapacity) ppLoads[loadCount++] = slot.pRenderInfo;
}

bool PreActorRenderer::ContainsSlot(const ActorSlot& slot) const {
    if (slotCount == 0) return false;
    const u32 typeIndex = slot.pInfo->typeIndex;
    s32 low = 0;
    s32 high = slotCount - 1;
    while (low < high) {
        const s32 middle = (low + high) / 2;
        const ActorSlot* pMiddle = ppSlots[middle];
        if (pMiddle == &slot) return true;
        const u32 middleType = pMiddle->pInfo->typeIndex;
        const bool isBefore =
            middleType != typeIndex ? middleType > typeIndex : std::greater<const ActorSlot*>()(pMiddle, &slot);
        if (isBefore) {
            low = middle + 1;
        } else {
            high = middle - 1;
        }
    }
    return ppSlots[low] == &slot;
}

f32 PreActorRenderer::GetLoadRank(const PreActorRenderInfo& info) const {
    return pTypeDistances[GetTypeSlot(info.pInfo != nullptr ? info.pInfo->typeIndex : 0xffffffffu)];
}

void PreActorRenderer::QueueLoads() {
    sead::HeapSort(ppLoads, loadCount, [this](const PreActorRenderInfo* pA, const PreActorRenderInfo* pB) {
        return GetLoadRank(*pA) <=> GetLoadRank(*pB);
    });
    for (s32 i = 0; i < loadCount; ++i) PushOnce(pLoader->loads, *ppLoads[i], PreActorRenderInfo::Flag_LoadQueued);
}

void PreActorRenderer::QueueFinishes() {
    nn::os::AcquireReadLock(&infoLock);
    for (s32 i = 0; i < infoCount; ++i) {
        PreActorRenderInfo& info = *ppInfos[i];
        if ((info.flags & PreActorRenderInfo::Flag_Unk14) != 0 || !info.IsLoadFinished()) continue;
        PushOnce(pLoader->finishes, info, PreActorRenderInfo::Flag_FinishQueued);
    }
    nn::os::ReleaseReadLock(&infoLock);
}

void PreActorRenderer::SortSlots() {
    std::sort(ppSlots, ppSlots + slotCount, [](const ActorSlot* pA, const ActorSlot* pB) {
        const u32 typeA = pA->pInfo->typeIndex;
        const u32 typeB = pB->pInfo->typeIndex;
        return typeA != typeB ? typeA > typeB : std::greater<const ActorSlot*>()(pA, pB);
    });
}

void PreActorRenderer::GroupSlots() {
    for (s32 i = 0; i < groupCount; ++i) {
        ppGroups[i]->pNextFree = pFreeGroups;
        pFreeGroups = ppGroups[i];
    }
    groupCount = 0;
    if (slotCount == 0) return;

    u32 typeIndex = ppSlots[0]->pInfo->typeIndex;
    s32 first = 0;
    bool hasParents = false;
    s32 parentsBefore = 0;
    s32 parents = 0;
    for (s32 i = 0; i < slotCount; ++i) {
        const ActorSlot& slot = *ppSlots[i];
        if (slot.pInfo->typeIndex != typeIndex) {
            AddGroup(typeIndex, first, i - first, hasParents, parentsBefore);
            typeIndex = slot.pInfo->typeIndex;
            first = i;
            hasParents = false;
            parentsBefore = parents;
        }
        if (slot.parentIndex != -1) {
            hasParents = true;
            ++parents;
        }
    }
    AddGroup(typeIndex, first, slotCount - first, hasParents, parentsBefore);
}

void PreActorRenderer::AddGroup(u32 typeIndex, s32 first, s32 count, bool hasParents, s32 parentsBefore) {
    PreActorGroup* pGroup = pFreeGroups;
    pFreeGroups = pGroup->pNextFree;
    if (groupCount < groupCapacity) ppGroups[groupCount++] = pGroup;
    pGroup->range.typeIndex = static_cast<u16>(typeIndex);
    pGroup->range.first = static_cast<u16>(first);
    pGroup->range.countAndFlags = static_cast<u16>((count & PreActorGroup::CountMask) |
                                             (hasParents ? PreActorGroup::Flag_HasParents : 0));
    pGroup->range.parentsBefore = static_cast<u16>(parentsBefore);
}

}  // namespace game
