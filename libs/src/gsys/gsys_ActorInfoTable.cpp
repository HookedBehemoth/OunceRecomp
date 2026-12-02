#include <cstring>

#include "gsys/gsys_ModelActorInfo.h"
#include "nn/util/util_Hash.h"

namespace gsys {

namespace {

constexpr u32 UnkBcBit15 = 1u << 15;
constexpr u32 UnkBcBit18 = 1u << 18;

}  // namespace

s32 ActorInfoTable::FindIndex(u32 hash) const {
    if (slotCount == 0) return -1;
    const u32 first = hash % slotCount;
    u32 slot = first;
    do {
        if (pHashes[slot] == hash) return pIndices ? pIndices[slot] : -1;
        if (pHashes[slot] == 0) return -1;
        slot = slot + 1 < slotCount ? slot + 1 : 0;
    } while (slot != first);
    return -1;
}

void ActorInfoTable::Insert(u32 hash, s16 index) {
    const u32 first = hash % slotCount;
    u32 slot = first;
    do {
        if (pHashes[slot] == 0) {
            pHashes[slot] = hash;
            pIndices[slot] = index;
            ++slotsUsed;
            return;
        }
        if (pHashes[slot] == hash) return;
        slot = slot + 1 < slotCount ? slot + 1 : 0;
    } while (slot != first);
}

void ActorInfoTable::InitRecord(const char* pName, s16 index) {
    ActorInfoRecord& record = pRecords[index];
    record.index = index;
    record.name[sizeof(record.name) - 1] = '\0';
    record.unk54 = 0;
    const usize length = strnlen(pName, sizeof(record.name) - 1);
    std::memcpy(record.name, pName, length);
    record.name[length] = '\0';
    FillActorInfoRecord(record, 0);
    NotifyActorInfoRecord(*this, record);

    if (!(record.unkBc & UnkBcBit15) || (record.unkBc & UnkBcBit18)) return;
    const bool hasNames = record.pValues && record.pValues->pUnk58[0] != '\0';
    const bool hasOther = record.pValues && record.pValues->pUnk78[0] != '\0';
    if (record.pUnkA0[0] == '\0' && !hasNames && !hasOther) return;
    ActorInfoBounds& bounds = pBounds[static_cast<u32>(index) < boundsCount ? index : 0];
    if (!(bounds.flags & ActorInfoBounds::Done)) CalcActorInfoBounds(bounds, record);
}

u32 ActorInfoTable::Lookup(const char* pName) {
    const u32 hash = nn::util::CalculateMurmur3Hash32(pName, 0);
    if (hash != 0) {
        if (const s32 index = FindIndex(hash); index >= 0) return static_cast<u32>(index);
    }
    nn::os::LockMutex(&mutex);
    u32 result = NoRecord;
    s32 found = hash != 0 ? FindIndex(hash) : -1;
    if (found >= 0) {
        result = static_cast<u32>(found);
    } else if (const u32 next = __atomic_fetch_add(&nextRecord, 1u, __ATOMIC_SEQ_CST); next < recordCount) {
        InitRecord(pName, static_cast<s16>(next));
        if (hash != 0) Insert(hash, static_cast<s16>(next));
        result = next;
    }
    nn::os::UnlockMutex(&mutex);
    return result;
}

const ActorInfoRecord* ActorInfoTable::Find(const char* pName) {
    const s32 index = static_cast<s16>(Lookup(pName));
    return static_cast<u32>(index) < recordCount ? &pRecords[index] : nullptr;
}

const ActorInfoRecord* FindActorInfo(const char* pName) { return GetActorInfoTable().Find(pName); }

}  // namespace gsys
