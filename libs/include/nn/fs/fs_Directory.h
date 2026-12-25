#pragma once

#include <cstddef>

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::fs {

struct DirectoryHandle {
    u64 value;
};

enum DirectoryEntryType : s32 {
    DirectoryEntryType_Directory = 0,
    DirectoryEntryType_File = 1,
};

struct DirectoryEntry {
    char name[0x301];
    u8 reserved0[3];
    s8 type;   ///< a DirectoryEntryType
    u8 reserved1[3];
    s64 fileSize;
};
static_assert(offsetof(DirectoryEntry, type) == 0x304 && sizeof(DirectoryEntry) == 0x310);

enum OpenDirectoryMode : int {
    OpenDirectoryMode_Directory = 1,
    OpenDirectoryMode_File = 2,
};

GUEST_REPLACE_SDK() u32 GetEntryType(DirectoryEntryType* pOutType, const char* pPath);
GUEST_REPLACE_SDK() u32 OpenDirectory(DirectoryHandle* pOutHandle, const char* pPath, int mode);
GUEST_REPLACE_SDK() void CloseDirectory(DirectoryHandle handle);
/// The next entries, at most `capacity`: how many; 0 at the end
GUEST_REPLACE_SDK() u32 ReadDirectory(s64* pOutCount, DirectoryEntry* pEntries, DirectoryHandle handle, s64 capacity);
/// All that the mode lists, read or not
GUEST_REPLACE_SDK() u32 GetDirectoryEntryCount(s64* pOutCount, DirectoryHandle handle);

GUEST_REPLACE_SDK() u32 CreateDirectory(const char* pPath);
/// A link inside, or in its place, goes itself: what it points to stays. An error when there is no such folder, or something
/// of it stays
GUEST_REPLACE_SDK() u32 DeleteDirectoryRecursively(const char* pPath);

}  // namespace nn::fs
