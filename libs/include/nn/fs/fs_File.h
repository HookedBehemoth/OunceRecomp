#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace nn::fs {

struct FileHandle {
    u64 value;
};
struct ReadOption;
struct WriteOption {
    int flags;   ///< WriteOptionFlag_*
};
enum : int { WriteOptionFlag_Flush = 1 };

enum OpenMode : int {
    OpenMode_Read = 1,
    OpenMode_Write = 2,
    OpenMode_AllowAppend = 4,
};

// A path is "<mount>:/<path>"; one that leaves its mount (a "." or ".." part) is not found
GUEST_REPLACE_SDK() u32 OpenFile(FileHandle* pOutHandle, const char* pPath, int mode);
GUEST_REPLACE_SDK() void CloseFile(FileHandle handle);
/// All of `size`, else an error
GUEST_REPLACE_SDK() u32 ReadFile(FileHandle handle, s64 offset, void* pBuffer, u64 size);
/// As much as there is
GUEST_REPLACE_SDK() u32 ReadFile(u64* pOutRead, FileHandle handle, s64 offset, void* pBuffer, u64 size);
GUEST_REPLACE_SDK() u32 ReadFile(u64* pOutRead, FileHandle handle, s64 offset, void* pBuffer, u64 size, const ReadOption& option);
GUEST_REPLACE_SDK() u32 WriteFile(FileHandle handle, s64 offset, const void* pBuffer, u64 size, const WriteOption& option);
GUEST_REPLACE_SDK() u32 FlushFile(FileHandle handle);
GUEST_REPLACE_SDK() u32 GetFileSize(s64* pOutSize, FileHandle handle);
GUEST_REPLACE_SDK() u32 SetFileSize(FileHandle handle, s64 size);

GUEST_REPLACE_SDK() u32 CreateFile(const char* pPath, s64 size);
GUEST_REPLACE_SDK() u32 DeleteFile(const char* pPath);
/// An error when the new name exists
GUEST_REPLACE_SDK() u32 RenameFile(const char* pPath, const char* pNewPath);

}  // namespace nn::fs
