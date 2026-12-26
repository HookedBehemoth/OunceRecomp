// Cameras found by name.
#pragma once

#include "game/game_ProcLink.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Projection.h"

namespace gsys {

/// A named camera
struct NamedCamera {
    u8 reserved00[8] = {};
    const sead::LookAtCamera* pCamera = nullptr;   // +0x8
    const sead::Projection* pProjection = nullptr;   // +0x10
};

/// Names (their hashes, in order) that stand for one camera slot.
struct CameraNameGroup {
    u32 capacity = 0;                 // +0x0
    u8 pad4[4] = {};
    const u32* pNameHashes = nullptr; // +0x8
    s32 count = 0;                    // +0x10
    u8 reserved14[0x24] = {};
    u32 slot = 0;                     // +0x38

    /// Whether the name is in the group
    bool Contains(u32 nameHash) const;
};
static_assert(NN_OFFSETOF(CameraNameGroup, slot) == 0x38);

/// All groups of names.
struct CameraNameTable {
    static constexpr s32 GroupCount = 32;

    u8 reserved000[8] = {};
    const CameraNameGroup* pGroups[GroupCount] = {};   // +0x8
    u32 usedGroups = 0;                                // +0x108: a bit per group
    u8 reserved10c[0x14] = {};
    nn::os::MutexType mutex;                           // +0x120
};
static_assert(NN_OFFSETOF(CameraNameTable, usedGroups) == 0x108);
static_assert(NN_OFFSETOF(CameraNameTable, mutex) == 0x120);

/// The table in use ([[g_84eb50a8] + 0x38]), null: none
CameraNameTable* GetCameraNameTable();

/// The camera manager (*[g_84c9e888]).
struct CameraManager {
    struct Slot {
        u8 reserved00[0xc] = {};
        s32 cameraIndex = 0;   // +0xc: -1: none
        u8 reserved10[8] = {};
    };
    struct Entry {
        game::ProcLink actor;                   // +0x00: whose camera it is
        const NamedCamera* pCamera = nullptr;   // +0x18
    };

    u8 reserved000[0x30] = {};
    Slot slots[16] = {};       // +0x30
    u8 reserved1b0[0x80] = {};
    Entry entries[32] = {};    // +0x230
};
static_assert(sizeof(CameraManager::Slot) == 0x18);
static_assert(sizeof(CameraManager::Entry) == 0x20);
static_assert(NN_OFFSETOF(CameraManager, entries) == 0x230);

/// The camera of that name, null: none (f_8035a0f0; by the name's hash f_83b17090)
const NamedCamera* FindNamedCamera(const CameraManager& manager, u32 nameHash);
const NamedCamera* FindNamedCamera(const CameraManager& manager, const char* pName);
/// Its entry in the manager, null: none
const CameraManager::Entry* FindCameraEntry(const CameraManager& manager, u32 nameHash);
const CameraManager::Entry* FindCameraEntry(const CameraManager& manager, const char* pName);

}  // namespace gsys
