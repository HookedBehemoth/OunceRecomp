#pragma once

#include "gsys/gsys_ModelUnit.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

/// The actor table's record of a name, or null (actor_info_lookup, not ported)
/// What is known of a record's actor besides (some of it)
struct ActorInfoBounds {
    u8 reserved00[0x3c] = {};
    u32 flags = 0;   // +0x3c: bit 8: done
    static constexpr u32 Done = 1u << 8;
};
static_assert(sizeof(ActorInfoBounds) == 0x40);

/// The actors' records by name; a name not met before gets the next record
struct ActorInfoTable {
    u32* pHashes = nullptr;                // +0x68: murmur3 of the name, 0: empty
    s16* pIndices = nullptr;               // +0x70: the record, < 0: none
    s32 slotsUsed = 0;                     // +0x78
    u32 slotCount = 0;                     // +0x7c
    nn::os::MutexType mutex;               // +0x80
    u32 recordCount = 0;                   // +0xa0
    ActorInfoRecord* pRecords = nullptr;   // +0xa8
    u32 boundsCount = 0;                   // +0xb0
    ActorInfoBounds* pBounds = nullptr;    // +0xb8
    u32 nextRecord = 0;                    // +0xc0: atomic

    const ActorInfoRecord* Find(const char* pName);

private:
    static constexpr u32 NoRecord = 0xffff;
    s32 FindIndex(u32 hash) const;
    u32 Lookup(const char* pName);
    void Insert(u32 hash, s16 index);
    void InitRecord(const char* pName, s16 index);
};

// ---- engine calls (not ported) ----

/// Find in the actors' table
const ActorInfoRecord* FindActorInfo(const char* pName);
ActorInfoTable& GetActorInfoTable();
void FillActorInfoRecord(ActorInfoRecord& record, s32 unk);
/// The table's hook at +0x150
void NotifyActorInfoRecord(ActorInfoTable& table, ActorInfoRecord& record);
void CalcActorInfoBounds(ActorInfoBounds& bounds, ActorInfoRecord& record);


}  // namespace gsys
