#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::account {
struct Uid {
    u64 low, high;
};
}  // namespace nn::account

/// The SDK's file system over folders of the PC's: a mount name stands for a folder. The results are the SDK's (module 2)
namespace nn::fs {

/// The game's RomFS (the --romfs folder), read-only; a mod's file takes the place of the game's
GUEST_REPLACE_SDK() u32 MountRom(const char* pName);
GUEST_REPLACE_SDK() u32 MountRom(const char* pName, void* pCache, u64 cacheSize);
/// (the host reads without the cache)
GUEST_REPLACE_SDK() u32 QueryMountRomCacheSize(u64* pOutSize);
/// <user>/save/<program id>/<uid>, ids in 16 hex digits and the uid's high half first: a title's saves are its own
GUEST_REPLACE_SDK() u32 MountSaveData(const char* pName, const account::Uid& uid);
/// <user>/temp/<program id>
GUEST_REPLACE_SDK() u32 MountTemporaryStorage(const char* pName);
GUEST_REPLACE_SDK() void Unmount(const char* pName);
/// What the game changed in a save mount counts from here on, all of it (libs/src/fs/fs_SaveJournal.h). An error while a file is
/// open for writing
GUEST_REPLACE_SDK() u32 Commit(const char* pName);

}  // namespace nn::fs
