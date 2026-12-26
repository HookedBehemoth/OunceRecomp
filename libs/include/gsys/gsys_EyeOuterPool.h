#pragma once
// The units that draw the actors' outer eyes while the actors fade

#include "engine/engine_Boundary.h"
#include "gsys/gsys_ModelUnit.h"
#include "nn/os/os_Mutex.h"
#include "sead/sead_SafeString.h"

namespace gsys {

struct ModelGroup;
struct RmScene;

/// The unit of an outer eye (game::gfx::ModelProceduralEyeOuter)
struct EyeOuterUnit : ModelUnitBase {
    u8 reserved090[0xd8 - 0x90];
    sead::BufferedSafeString name;           // +0xd8
};
static_assert(NN_OFFSETOF(EyeOuterUnit, name) == 0xd8);

/// The pool: a unit for each model that asks for one
struct EyeOuterPool {
    struct Entry {
        const void* pVtable = nullptr;       // (the game tells the entry when it is taken and given back: nothing)
        s32 index = 0;                       // +0x08
        u8 reserved0c[4] = {};
        ModelUnit* pUnit = nullptr;          // +0x10: an EyeOuterUnit
    };
    struct EntryList {
        s32 count = 0;
        s32 capacity = 0;
        Entry** ppEntries = nullptr;

        void Add(Entry& entry) {
            if (count < capacity) ppEntries[count++] = &entry;
        }
    };
    static constexpr s32 NoEntry = -1;

    nn::os::MutexType mutex;                 // +0x00
    u32 entryCount = 0;                      // +0x20
    u8 reserved24[4] = {};
    Entry* pEntries = nullptr;               // +0x28
    EntryList freeEntries;                   // +0x30: taken from the end
    EntryList usedEntries;                   // +0x40

    Entry& GetEntry(s32 index) const { return pEntries[static_cast<u32>(index) < entryCount ? index : 0]; }
    /// The index of an entry nobody uses, or NoEntry
    s32 Take();
    void GiveBack(s32 index);
};
static_assert(sizeof(EyeOuterPool::Entry) == 0x18);
static_assert(sizeof(EyeOuterPool) == 0x50);

/// EyeOuterPool::GiveBack of the scene's pool (NoEntry: nothing)
GUEST_REPLACE() void GiveBackEyeOuter(RmScene& scene, s32 index);

/// The outer eye's shapes drawn right after the shape of the group's models that has one (o_special_material_behave 7)
void OrderEyeOuter(const ModelUnit& eyeOuter, const ModelGroup& group);

}  // namespace gsys
