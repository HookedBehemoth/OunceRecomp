// The precomputed culling's lists: which are asked for and which are given back
#include <new>

#include "game/game_PrecomputedCulling.h"
#include "nn/os/os_Atomic.h"

namespace game {

s32 PrecomputedCullingEntry::Drop() {
    nn::os::AtomicRef<s32> count(useCount);
    s32 old = count.load();
    while (!count.compare_exchange_weak(old, old == 0 || old == Use_Queued ? Use_Dropped : old)) {
    }
    return old;
}

PrecomputedCullingEntry* PrecomputedCullingEntryList::Add() {
    Node* pNode = pFree;
    pFree = pNode->pNextFree;
    PrecomputedCullingEntry* pEntry = new (pNode) PrecomputedCullingEntry;
    ppEntries[count++] = pEntry;
    return pEntry;
}

void PrecomputedCullingEntryList::Free(PrecomputedCullingEntry* pEntry) {
    pEntry->load.Finalize();
    Node* pNode = reinterpret_cast<Node*>(pEntry);
    pNode->pNextFree = pFree;
    pFree = pNode;
}

void PrecomputedCullingEntryList::RemoveLast() {
    if (count > 0) Free(ppEntries[--count]);
}

void PrecomputedCullingEntryList::Clear() {
    for (s32 i = 0; i < count; ++i) Free(ppEntries[i]);
    count = 0;
}

void PrecomputedCullingEntryList::RemoveDropped() {
    s32 keptCount = 0;
    for (s32 i = 0; i < count; ++i) {
        if (ppEntries[i]->useCount == PrecomputedCullingEntry::Use_Dropped) {
            Free(ppEntries[i]);
        } else {
            ppEntries[keptCount++] = ppEntries[i];
        }
    }
    count = keptCount;
}

void PrecomputedCulling::PackQueue() {
    packedCount = 0;
    while (PrecomputedCullingEntry* pEntry = queue.Pop()) {
        if (packedCount < packedCapacity) ppPacked[packedCount++] = pEntry;
    }
    queue.Clear();
    for (s32 i = 0; i < packedCount; ++i) queue.Push(ppPacked[i]);
    packedCount = 0;
}

bool PrecomputedCulling::QueueEntry(PrecomputedCullingEntry* pEntry) {
    if (pThread == nullptr) return false;
    nn::os::LockMutex(&queueMutex);
    if (queue.IsFull()) PackQueue();
    const bool isQueued = !queue.IsFull() && queue.Push(pEntry);
    nn::os::UnlockMutex(&queueMutex);
    if (isQueued && pThread != nullptr) pThread->SendMessage(1, sead::MessageQueue::BlockType::NoBlock);
    return isQueued;
}

void PrecomputedCulling::RequestLists() {
    for (s32 i = 0; i < candidateCount; ++i) {
        const u64 boxId = pCandidates[i].boxId;
        if (entries.Find(boxId) != nullptr || entries.count >= entries.capacity) continue;
        PrecomputedCullingEntry* pEntry = entries.Add();
        pEntry->path.format("PreComputedCulling/RuntimeId/%016llx.bcul", static_cast<unsigned long long>(boxId));
        pEntry->boxId = boxId;
        pEntry->useCount = PrecomputedCullingEntry::Use_Queued;
        if (!QueueEntry(pEntry)) entries.RemoveLast();
    }
}

void PrecomputedCulling::ReleaseLists() {
    nn::os::LockMutex(&queueMutex);
    for (s32 i = 0; i < entries.count; ++i) {
        PrecomputedCullingEntry& entry = *entries.ppEntries[i];
        if (keptBoxes.Contains(entry.boxId)) continue;
        const s32 use = entry.Drop();
        if (use == 0) entry.load.Unload();
        if (use == 0 || use == PrecomputedCullingEntry::Use_Queued || use == PrecomputedCullingEntry::Use_Dropped) {
            queue.Remove(&entry);
        }
    }
    entries.RemoveDropped();
    nn::os::UnlockMutex(&queueMutex);
}

}  // namespace game
