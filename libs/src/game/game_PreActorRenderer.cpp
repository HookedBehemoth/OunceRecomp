// The pre-actors' renderer (game::PreActorRenderer::Update): the placements collected, the types loaded, the collected
// placements sorted and grouped by type, then the list that is not drawn filled from them
#include "game/game_PreActorRenderer.h"
#include "engine/engine_Calls.h"
#include "nn/os/os_Atomic.h"

#include <bit>
#include <cstdint>
#include <cstring>
#include <limits>

namespace game {

namespace {

constexpr u32 kInfinityBits = 0x7f800000;
constexpr u32 kAbsMask = 0x7fffffff;
constexpr f32 kLargest = std::numeric_limits<f32>::max();

/// The engine's inline heap sort of a list (1-based in its heap): PicksRight(left, right) picks the right child, Stays(v,
/// child) leaves v above that child
template <typename T, typename PicksRight, typename Stays>
void HeapSort(T* pItems, s32 count, PicksRight picksRight, Stays stays) {
    if (count < 2) return;
    T* const pHeap = pItems - 1;
    for (s64 top = static_cast<u32>(count) >> 1; top > 0; --top) {
        T value = pHeap[top];
        s32 place = static_cast<s32>(top);
        for (s32 child = place * 2; child <= count;) {
            if (child < count && picksRight(pHeap[child], pHeap[child + 1])) child |= 1;
            if (stays(value, pHeap[child])) break;
            pHeap[place] = pHeap[child];
            place = child;
            child = place * 2;
        }
        pHeap[place] = value;
    }
    s64 size = count;
    T last = pHeap[size];
    pHeap[size] = pItems[0];
    while (size > 2) {
        const s64 end = size--;
        s32 place = 1;
        for (s32 child = 2;;) {
            if (size > child && picksRight(pHeap[child], pHeap[child + 1])) child |= 1;
            if (stays(last, pHeap[child])) break;
            pHeap[place] = pHeap[child];
            place = child;
            child = place * 2;
            if (end <= child) break;
        }
        pHeap[place] = last;
        last = pHeap[size];
        pHeap[size] = pItems[0];
    }
    pItems[0] = last;
}

/// The placement that decides a placement's load: the one it refers to, when it has one
ActorSlot& GetLoadSlot(ActorSlot& slot) {
    if (!IsEveryLoadByReference() && !NN_UTIL_HAS_ANY(slot.pInfo->flags, ActorInfoFlag::LoadByReference)) return slot;
    const ActorLinkTable& table = GetActorLinkTable();
    u32 index = slot.firstLink;
    while (index != ActorLink::None) {
        const ActorLink& link = table.pLinks[static_cast<s32>(index)];
        if (link.pTarget != nullptr && NN_UTIL_HAS_ANY(link.pTarget->pInfo->flags, ActorInfoFlag::FarActor) &&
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
    return (slot.stateFlags & ActorSlotState::DisplayMask) == ActorSlotState::DisplayValue;
}

/// The types sort by it, the lowest first (a NaN distance stays NaN).
f32 MakeLoadRank(const ActorInfo& info, f32 distance) {
    const ActorInfoFlag flags = info.flags;
    if (NN_UTIL_HAS_ANY(flags, ActorInfoFlag::LoadFirst)) return -kLargest;
    if (NN_UTIL_HAS_ANY(flags, ActorInfoFlag::LoadEarly)) return distance <= 0.0f ? -kLargest : -1.0f / distance;
    const f32 clamped = distance > kLargest ? kLargest : distance;
    return distance < 0.0f ? 0.0f : clamped;
}

bool IsInfinite(f32 value) { return (std::bit_cast<u32>(value) & kAbsMask) == kInfinityBits; }

/// False when the placement is marked as not to be displayed
bool MarkUsed(PreActorRenderInfo& info) {
    nn::os::AtomicRef<s32> frames(info.unusedFrames);
    s32 old = info.unusedFrames;
    while (old >= 0) {
        if (frames.compare_exchange_strong(old, 0, nn::os::MemoryOrder_Relaxed)) return true;
    }
    return false;
}

/// Sets the flag and pushes; the flag is cleared again when the queue has no room.
void PushOnce(TaskQueue<PreActorRenderInfo>& queue, PreActorRenderInfo& info, PreActorRenderInfoFlag flag) {
    if (NN_UTIL_HAS_ANY(info.flags, flag)) return;
    nn::os::AtomicRef<PreActorRenderInfoFlag> flags(info.flags);
    flags.fetch_or(flag, nn::os::MemoryOrder_Relaxed);
    nn::os::AtomicThreadFence(nn::os::MemoryOrder_SeqCst);
    if (queue.IsFull() || !PushPreActorTask(queue, &info)) flags.fetch_and(~flag, nn::os::MemoryOrder_Relaxed);
}

/// The collected placements' order: by type, then by address, the larger first
bool IsAfter(const ActorSlot* pA, const ActorSlot* pB) {
    const u32 typeA = pA->pInfo->typeIndex;
    const u32 typeB = pB->pInfo->typeIndex;
    return typeA != typeB ? typeA > typeB : reinterpret_cast<uintptr_t>(pA) > reinterpret_cast<uintptr_t>(pB);
}

}  // namespace

void PreActorSlotObserver::BeginFrame() {
    if (unk04 < unk00) {
        ++frame;
    } else {
        isStopped = 1;
    }
}

const ActorLinkTable& GetActorLinkTable() { return *s_pPlacementManager->pLinks; }

bool IsEveryLoadByReference() {
    return nn::util::HasAny(s_pPlacementManager->flags268, PlacementManagerFlag::EveryLoadByReference);
}

void PreActorRenderer::CollectSlots(const sead::Buffer<ActorSlot*>& frameSlots, ActorJudge& judge,
                                    PreActorSlotObserver* pObserver) {
    slotCount = 0;
    loadCount = 0;
    for (s32 i = 0; i < typeCount; ++i) pTypeDistances[i] = std::numeric_limits<f32>::infinity();
    if (pObserver != nullptr) pObserver->BeginFrame();

    for (s32 i = 0; i < frameSlots.size(); ++i) {
        ActorSlot& slot = *frameSlots[i];
        if (!NN_UTIL_HAS_ANY(slot.stateFlags, ActorSlotState::PreActor) || slot.pRenderInfo == nullptr) continue;
        if (!NN_UTIL_HAS_ANY(slot.pRenderInfo->flags, PreActorRenderInfoFlag::Drawable)) continue;
        if (!NN_UTIL_HAS_ANY(slot.pRenderInfo->flags, PreActorRenderInfoFlag::Loaded)) JudgeTypeLoad(slot, judge);

        if ((slot.stateFlags & ActorSlotState::CollectMask) != ActorSlotState::CollectValue) continue;
        if (slotCount >= slotCapacity || !MarkUsed(*slot.pRenderInfo)) continue;
        if (slotCount < slotCapacity) ppSlots[slotCount++] = &slot;

        if (pObserver == nullptr || !IsDisplayed(slot)) continue;
        if (!IsHiddenByReference(slot)) pObserver->Add(slot);
    }
    if (pObserver != nullptr) pObserver->Update();
}

bool PreActorRenderer::IsHiddenByReference(const ActorSlot& slot) const {
    if (!NN_UTIL_HAS_ANY(slot.pInfo->flags, ActorInfoFlag::FarActor)) return false;
    const ActorSlot* pReferring = GetReferringSlot(slot);
    if (pReferring == nullptr) return false;
    if (!IsDisplayed(*pReferring)) return true;
    const PreActorRenderInfo* pInfo = pReferring->pRenderInfo;
    if (pInfo == nullptr) return false;
    const PreActorRenderInfoFlag flags = nn::os::AtomicRef<PreActorRenderInfoFlag>(const_cast<PreActorRenderInfoFlag&>(pInfo->flags)).load(nn::os::MemoryOrder_Acquire);
    return NN_UTIL_HAS_ANY(flags, PreActorRenderInfoFlag::HidesReference) && ContainsSlot(*pReferring);
}

void PreActorRenderer::JudgeTypeLoad(ActorSlot& slot, ActorJudge& judge) {
    ActorSlot& loadSlot = GetLoadSlot(slot);
    if (!judge.JudgeLoad(loadSlot)) return;
    const u32 typeIndex = slot.pInfo->typeIndex;
    const f32 rank = MakeLoadRank(*slot.pInfo, judge.GetLoadDistance(loadSlot));
    f32& lowest = pTypeDistances[typeIndex < static_cast<u32>(typeCount) ? typeIndex : 0];
    if (!IsInfinite(lowest)) {
        lowest = rank < lowest ? rank : lowest;
        return;
    }
    lowest = rank;
    if (!nn::util::HasAny(flags600, PreActorRendererFlag::NoLoads) && loadCount < loadCapacity) ppLoads[loadCount++] = slot.pRenderInfo;
}

bool PreActorRenderer::ContainsSlot(const ActorSlot& slot) const {
    if (slotCount == 0) return false;
    const u32 typeIndex = slot.pInfo->typeIndex;
    s32 low = 0;
    s32 high = slotCount - 1;
    while (low < high) {
        const u32 middle = static_cast<u32>(low + high) >> 1;
        const ActorSlot* pMiddle = ppSlots[middle];
        if (pMiddle->pInfo->typeIndex == typeIndex && pMiddle == &slot) return true;
        if (IsAfter(pMiddle, &slot)) {
            low = static_cast<s32>(middle) + 1;
        } else {
            high = static_cast<s32>(middle) - 1;
        }
    }
    const ActorSlot* pFound = ppSlots[static_cast<u32>(low)];
    return pFound == &slot && pFound->pInfo->typeIndex == typeIndex;
}

f32 PreActorRenderer::GetLoadRank(const PreActorRenderInfo& info) const {
    return pTypeDistances[GetTypeSlot(info.pInfo != nullptr ? info.pInfo->typeIndex : 0xffffffffu)];
}

void PreActorRenderer::QueueLoads() {
    HeapSort(
        ppLoads, loadCount,
        [this](const PreActorRenderInfo* pLeft, const PreActorRenderInfo* pRight) {
            return GetLoadRank(*pLeft) < GetLoadRank(*pRight);
        },
        [this](const PreActorRenderInfo* pValue, const PreActorRenderInfo* pChild) {
            return GetLoadRank(*pValue) - GetLoadRank(*pChild) >= 0.0f;
        });
    for (s32 i = 0; i < loadCount; ++i) PushOnce(pLoader->loads, *ppLoads[i], PreActorRenderInfoFlag::LoadQueued);
}

void PreActorRenderer::SortSlots() {
    HeapSort(ppSlots, slotCount, IsAfter, [](const ActorSlot* pValue, const ActorSlot* pChild) {
        return !IsAfter(pValue, pChild);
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
    if (pGroup != nullptr) pFreeGroups = pGroup->pNextFree;
    pGroup->pNextFree = nullptr;
    u16 ready = 0;
    if (groupCount < groupCapacity) {
        ppGroups[groupCount++] = pGroup;
        ready = pGroup->range.countAndFlags & nn::util::ToUnderlying(PreActorRangeFlag::ModelReady);
    }
    pGroup->range.first = static_cast<u16>(first);
    pGroup->range.typeIndex = static_cast<u16>(typeIndex);
    pGroup->range.parentsBefore = static_cast<u16>(parentsBefore);
    pGroup->range.countAndFlags = static_cast<u16>((hasParents ? nn::util::ToUnderlying(PreActorRangeFlag::HasParents) : 0) |
                                                   (count & PreActorGroup::CountMask) | ready);
}

void PreActorRenderer::QueueFinishes() {
    nn::os::AcquireReadLock(&infoLock);
    for (s32 i = 0; i < infoCount; ++i) {
        PreActorRenderInfo& info = *ppInfos[i];
        if (NN_UTIL_HAS_ANY(info.flags, PreActorRenderInfoFlag::Unk14) || !info.IsLoadFinished()) continue;
        PushOnce(pLoader->finishes, info, PreActorRenderInfoFlag::FinishQueued);
    }
    nn::os::ReleaseReadLock(&infoLock);
}

bool PreActorRenderer::Update(const sead::Buffer<ActorSlot*>& frameSlots) {
    if (s_pPlacementManager == nullptr) return false;
    ActorJudge& judge = GetActorJudge();
    nn::os::LockMutex(&mutex);
    PreActorEffectLinks* const pLinks = s_pPreActorEffectLinks;
    CollectSlots(frameSlots, judge, pLinks != nullptr ? &pLinks->observer : nullptr);
    QueueLoads();
    SortSlots();
    nn::os::UnlockMutex(&mutex);
    GroupSlots();
    QueueFinishes();

    nn::os::LockMutex(&listMutex);
    if (isListLocked == 1) {
        nn::os::UnlockMutex(&listMutex);
        return false;
    }
    const u8 filled = filledList;
    const u8 drawn = drawnList;
    nn::os::UnlockMutex(&listMutex);
    if (filled != drawn) return false;

    PreActorParentList* const pParents = static_cast<const PreActorPhysicsSystem*>(engine::pPhysicsSystem)->pWorld->pParents;
    PreActorBakes& bakes = *s_pBakeSystem->pPreActorBakes;
    bakes.BeginFrame(static_cast<BakeConfigFlag>(s_pBakeSystem->files.configFlags));

    nn::os::LockMutex(&listMutex);
    filledList = drawnList;
    const u32 listIndex = ~drawnList & 1u;
    nn::os::UnlockMutex(&listMutex);

    const s32 recordCount = FillList(listIndex, pParents, bakes);
    bakes.EndFrame();
    FinishList(listIndex, recordCount);
    return true;
}

}  // namespace game
