#pragma once

#include "gsys/gsys_ModelUnit.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

/// The actor table's record of a name, or null (actor_info_lookup, not ported)
/// Values of unknown use, one per entry of ActorInfoValues::unk10
struct ActorInfoBoundsEntry {
    u16 unk00 = 1;
    u32 unk04[9] = {};
};
static_assert(sizeof(ActorInfoBoundsEntry) == 0x28);

struct ActorInfoBoundsBlock {
    u64 unk00 = 0;
    u16 unk08 = 1;
    u32 unk0c[9] = {};
    u32 entryCount = 0;                         // +0x30
    ActorInfoBoundsEntry* pEntries = nullptr;   // +0x38
    u64 unk40[2] = {};
};
static_assert(sizeof(ActorInfoBoundsBlock) == 0x50);
static_assert(NN_OFFSETOF(ActorInfoBoundsBlock, pEntries) == 0x38);

/// What is known of a record's actor besides (some of it)
struct ActorInfoBounds {
    const ActorInfoRecord* pRecord = nullptr;   // +0x00
    ActorInfoBoundsBlock* pBlock = nullptr;     // +0x08
    u8 reserved10[0x2c] = {};
    u32 flags = 0;   // +0x3c: bit 8: done
    static constexpr u32 Done = 1u << 8;
};
static_assert(sizeof(ActorInfoBounds) == 0x40);

/// Told of every new record
struct ActorInfoHook {
    virtual void OnRecord(ActorInfoRecord& record) = 0;
};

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
    ActorInfoHook* pHook = nullptr;        // +0x150: part of the table

    const ActorInfoRecord* Find(const char* pName);

private:
    static constexpr u32 NoRecord = 0xffff;
    s32 FindIndex(u32 hash) const;
    u32 Lookup(const char* pName);
    void Insert(u32 hash, s16 index);
    void InitRecord(const char* pName, s16 index);
};

/// A record from its name (gsys_ActorInfoRecord.cpp); `fromParam`: not from the ActorInfo values
void FillActorInfoRecord(ActorInfoRecord& record, s32 fromParam);
void CalcActorInfoBounds(ActorInfoBounds& bounds, ActorInfoRecord& record);

// ---- engine calls (not ported) ----

/// Find in the actors' table
const ActorInfoRecord* FindActorInfo(const char* pName);
ActorInfoTable& GetActorInfoTable();
/// The ActorParam file of a resource path, or -1
s32 FindActorParamIndex(const char* pPath);
const ActorInfoValues* FindActorInfoValues(const char* pName);
/// From the actor's ActorParam file
void FillActorInfoRecordFromParam(ActorInfoRecord& record);
/// Of the actor info's heap; may be null
void* AllocActorInfoMemory(u64 size, s32 alignment);


}  // namespace gsys
