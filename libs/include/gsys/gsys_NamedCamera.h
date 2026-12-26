// Cameras found by name.
#pragma once

#include "game/game_ProcLink.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_ContainerOf.h"
#include "sead/sead_Camera.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_Projection.h"

namespace gsys {

/// One that shows a camera, a link of NamedCamera::users: its layers, of which the first that is set counts
struct NamedCameraUser {
    static constexpr s32 NoLayer = -1;
    struct LayerItem {
        s32 layer;
        u8 reserved04[4];
        sead::ListNode link;   // +0x8
    };

    sead::ListNode layers;     // +0x000: of LayerItem
    u8 reserved010[0x1b0 - 0x10];
    sead::ListNode link;       // +0x1b0

    static const NamedCameraUser& Of(const sead::ListNode& link) { return *nn::util::ContainerOf(&link, &NamedCameraUser::link); }
    /// The layer's number (agl::lyr::FindLayer3D), or NoLayer
    s32 GetLayer() const;
};
static_assert(NN_OFFSETOF(NamedCameraUser, link) == 0x1b0);

/// A named camera
struct NamedCamera {
    u8 reserved00[8] = {};
    const sead::LookAtCamera* pCamera = nullptr;   // +0x8
    const sead::ProjectionRoot* pProjection = nullptr;   // +0x10
    sead::ListNode users{};                          // +0x18: of NamedCameraUser
};
static_assert(NN_OFFSETOF(NamedCamera, users) == 0x18);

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
    u8 reserved630[0x18] = {};
    mutable nn::os::MutexType viewMutex{};   // +0x648: held while a camera's place and lens are written
};
static_assert(sizeof(CameraManager::Slot) == 0x18);
static_assert(sizeof(CameraManager::Entry) == 0x20);
static_assert(NN_OFFSETOF(CameraManager, entries) == 0x230);
static_assert(NN_OFFSETOF(CameraManager, viewMutex) == 0x648);

/// The camera of that name, null: none (f_8035a0f0; by the name's hash f_83b17090)
const NamedCamera* FindNamedCamera(const CameraManager& manager, u32 nameHash);
const NamedCamera* FindNamedCamera(const CameraManager& manager, const char* pName);
/// Its entry in the manager, null: none
const CameraManager::Entry* FindCameraEntry(const CameraManager& manager, u32 nameHash);
const CameraManager::Entry* FindCameraEntry(const CameraManager& manager, const char* pName);

}  // namespace gsys
