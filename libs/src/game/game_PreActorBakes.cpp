#include "game/game_PreActorBakes.h"

#include <atomic>

namespace game {

gsys::BakeEntry* BakeEntryPool::Allocate() {
    std::atomic_ref<u64> rHead(head);
    u64 old = rHead.load(std::memory_order_acquire);
    for (;;) {
        const u32 index = static_cast<u32>(old);
        if (index == None) return nullptr;
        const u32 next = *reinterpret_cast<const u32*>(&pEntries[index]);
        const u64 tag = (old & ~static_cast<u64>(None)) + TagUnit;
        // (the engine's load of the index keeps its sign)
        if (rHead.compare_exchange_strong(old, tag | static_cast<u64>(static_cast<s64>(static_cast<s32>(next))))) {
            return new (&pEntries[index]) gsys::BakeEntry;
        }
    }
}

void PreActorBakes::BeginFrame(u32 configFlags) {
    isInFrame = 1;
    ++serial;
    const bool isOn = (configFlags & ConfigFlag_Enabled) && (configFlags & ConfigFlag_PreActors);
    isEnabled = isOn ? unk10 & 1 : 0;
    unk13 = (configFlags & ConfigFlag_Unk3) != 0;
}

u32 PreActorBakes::AcquireIndex(ActorSlot& slot) {
    const u32 old = slot.bakeIndex;
    if (old != ActorSlot::NoBakeIndex && old < count && slots.get(static_cast<s32>(old)) == &slot) {
        serials.get(static_cast<s32>(old)) = serial;
        return old;
    }
    slot.bakeIndex = ActorSlot::NoBakeIndex;
    if (count >= capacity) return ActorSlot::NoBakeIndex;
    const u16 index = static_cast<u16>(count++);
    if (index == ActorSlot::NoBakeIndex) return index;
    slot.bakeIndex = index;
    slots.get(index) = &slot;
    serials.get(index) = serial;
    entries.get(index) = nullptr;
    probePoints.get(index) = 0;
    return index;
}

void PreActorBakes::ReleaseEntry(gsys::BakeEntry*& rpEntry) {
    nn::os::LockMutex(&releaseMutex);
    sead::PtrArray<gsys::BakeEntry>& list = releases[frame & 1];
    if (!list.isFull()) {
        list.pushBack(rpEntry);
        rpEntry = nullptr;
    }
    nn::os::UnlockMutex(&releaseMutex);
}

void PreActorBakes::WriteWords(u32 index, u32 list, gsys::ModelInstance& instance, const gsys::BakeModelObject& model,
                               const PreActorBakeGlobals& globals) {
    PreActorRecord& record = *slots.get(static_cast<s32>(index))->pRecords[list < 2 ? list : 0];
    entries.get(static_cast<s32>(index))->BuildWords(record.bakeWords, &model, false, globals.options, globals.usesFileIndices);
    instance.SetBakeWords(record.bakeWords, globals.system.files.instanceRow, globals.members);
}

void PreActorBakes::UpdateBake(u32 index, u32 list, gsys::ModelInstance& instance, const gsys::BakeModelObject& model,
                               const PreActorBakeGlobals& globals) {
    gsys::BakeFileList& files = globals.system.files;
    gsys::BakeEntry*& rpEntry = entries.get(static_cast<s32>(index));
    if (rpEntry != nullptr) {
        if (rpEntry->pData != nullptr) {
            if (files.IsBindOutdated(*rpEntry, &model, globals.options)) {
                ReleaseEntry(rpEntry);
            } else {
                WriteWords(index, list, instance, model, globals);
            }
        }
        if (rpEntry != nullptr) return;
    }

    if (pSpare == nullptr) {
        pSpare = pool.Allocate();
        if (pSpare == nullptr) return;
        std::atomic_ref<s32>(entryCount).fetch_add(1);
    }
    const ActorSlot& slot = *slots.get(static_cast<s32>(index));
    const gsys::BakeKey key = MakeBakeKey(slot.hash, 0);
    gsys::BakeEntry& entry = *pSpare;
    if (entry.pData != nullptr) {
        entry.pData->RemoveReference();
        entry.pData = nullptr;
    }
    for (gsys::BakeModelId& id : entry.ids) {
        id.element = -1;
        id.model = -1;
    }
    entry.key.guid = key.guid;
    entry.key.check = key.check;
    if (!key.IsValid() || !files.Bind(entry, &model, globals.options, globals.usesFileIndices)) return;
    rpEntry = pSpare;
    pSpare = nullptr;
    WriteWords(index, list, instance, model, globals);
}

void PreActorBakes::UpdateProbePoint(u32 index, u32 list, const gsys::BakeModelObject& model, BakeSystem& system) {
    const ActorSlot& slot = *slots.get(static_cast<s32>(index));
    if (!probeFilter.IsAccepted(&model)) return;
    PreActorRecord& record = *slot.pRecords[list < 2 ? list : 0];
    u32& rPoint = probePoints.get(static_cast<s32>(index));
    if (rPoint == 0) {
        BakeProbePoints& points = system.GetPoints();
        rPoint = points.Allocate();
        // at the middle of the model's box
        nn::util::Float3 center = {};
        if (const ActorInfoRow* pRow = slot.pInfo->pRow) {
            center.x = (pRow->boxMax.x + pRow->boxMin.x) * 0.5f;
            center.y = (pRow->boxMax.y + pRow->boxMin.y) * 0.5f;
            center.z = (pRow->boxMax.z + pRow->boxMin.z) * 0.5f;
        }
        const auto& m = slot.rotation;
        nn::util::Float3 position;
        position.x = m[0][0] * center.x + m[0][1] * center.y + m[0][2] * center.z + slot.position.x;
        position.y = m[1][0] * center.x + m[1][1] * center.y + m[1][2] * center.z + slot.position.y;
        position.z = m[2][0] * center.x + m[2][1] * center.y + m[2][2] * center.z + slot.position.z;
        points.SetPosition(rPoint, position);
    }
    record.probePoint = rPoint;
}

void PreActorBakes::Update(u32 list, ActorSlot* pSlot, gsys::ModelInstance* pInstance,
                           const gsys::BakeModelObject* pModel, const PreActorBakeGlobals& globals) {
    if (pSlot == nullptr || !(isInFrame & 1) || pModel == nullptr || pInstance == nullptr || !(isEnabled & 1)) return;
    nn::os::LockMutex(&mutex);
    const u32 index = AcquireIndex(*pSlot);
    if (index != ActorSlot::NoBakeIndex) {
        if (pSlot->flags98 & ActorSlot::Flag98_Baked) UpdateBake(index, list, *pInstance, *pModel, globals);
        if (globals.system.hasProbePoints == 1) UpdateProbePoint(index, list, *pModel, globals.system);
    }
    nn::os::UnlockMutex(&mutex);
}

void PreActorBakes::RemoveAt(u32 index) {
    const u32 last = --count;
    ActorSlot* const pSlot = slots.get(static_cast<s32>(last));
    gsys::BakeEntry* const pEntry = entries.get(static_cast<s32>(last));
    const u32 lastSerial = serials.get(static_cast<s32>(last));
    const u32 point = probePoints.get(static_cast<s32>(last));
    if (lastSerial == serial) pSlot->bakeIndex = static_cast<u16>(index);
    slots.get(static_cast<s32>(index)) = pSlot;
    entries.get(static_cast<s32>(index)) = pEntry;
    serials.get(static_cast<s32>(index)) = lastSerial;
    probePoints.get(static_cast<s32>(index)) = point;
    slots.get(static_cast<s32>(last)) = nullptr;
    entries.get(static_cast<s32>(last)) = nullptr;
    serials.get(static_cast<s32>(last)) = 0;
    probePoints.get(static_cast<s32>(last)) = 0;
}

void PreActorBakes::EndFrame(const PreActorBakeGlobals& globals) {
    nn::os::LockMutex(&mutex);
    for (s32 i = 0; i < static_cast<s32>(count); ++i) {
        if (serials.get(i) == serial) continue;
        gsys::BakeEntry*& rpEntry = entries.get(i);
        if (rpEntry != nullptr) ReleaseEntry(rpEntry);
        if (globals.system.hasProbePoints == 1) {
            u32& rPoint = probePoints.get(i);
            if (rPoint != 0) {
                globals.system.GetPoints().Free(rPoint);
                rPoint = 0;
            }
        }
        // (what could not be given back waits for a later frame)
        if (rpEntry != nullptr || probePoints.get(i) != 0) continue;
        RemoveAt(static_cast<u32>(i));
        --i;
    }
    isInFrame = 0;
    nn::os::UnlockMutex(&mutex);
}

}  // namespace game
