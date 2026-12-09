#pragma once

#include <cstddef>

#include "nn/types.h"
#include "sead/sead_SafeString.h"

// sead's files as the engine's loaders open and read them: the handle (on the loader's stack) and the parts of
// FileDevice the engine inlines (tryOpen, tryRead, the handle's destructor). The devices' own functions are the game's

namespace sead {

class FileDevice;

/// The file handle class's table of virtual functions (its address point is 0x10 bytes in)
__attribute__((weak)) extern unsigned char pFileHandleVtable[];

/// sead::FileHandle (0x40 bytes)
struct FileHandle {
    /// Empty, with the handle class's table
    FileHandle();
    /// Closed through the device it was opened with, when it is open
    ~FileHandle();
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;

    /// FileHandle::tryRead: the device's read (false with no device)
    bool TryRead(u32* pReadSize, u8* pBuffer, u32 size);

    const void* pVirtuals;                 // +0x00
    FileDevice* pDevice = nullptr;         // +0x08: the device that opened the file
    FileDevice* pOriginalDevice = nullptr; // +0x10: the device asked (it closes the file)
    u8 handleBuffer[0x20] = {};            // +0x18: the device's
    u32 divSize = 0;                       // +0x38: the largest read at once (0: no limit)
    u8 unk3c[4];
};
static_assert(offsetof(FileHandle, pOriginalDevice) == 0x10);
static_assert(offsetof(FileHandle, divSize) == 0x38);
static_assert(sizeof(FileHandle) == 0x40);

/// sead::FileDevice: what the inlined code reads (its virtual functions are engine calls)
class FileDevice {
public:
    /// FileDevice::tryOpen as the engine inlines it: the device that opened the file (also the handle's), or null
    FileDevice* TryOpen(FileHandle* pHandle, const SafeString& path, s32 flag, u32 divSize);
    /// FileDevice::tryRead as the engine inlines it: at most divSize at once, until a read comes back short
    bool TryRead(u32* pReadSize, FileHandle* pHandle, u8* pBuffer, u32 size);

    // ---- engine calls ----

    /// Its virtual +0x20: the path told (a trace; nothing by default)
    void TraceFilePath(const SafeString& path);
    /// Its virtual +0x48: whether the handle is this device's
    bool IsMatchDevice(const FileHandle* pHandle);
    /// Its virtual +0x68: the file opened, the device that opened it or null
    FileDevice* DoOpen(FileHandle* pHandle, const SafeString& path, s32 flag);
    /// Its virtual +0x90: one read
    bool DoRead(u32* pReadSize, FileHandle* pHandle, u8* pBuffer, u32 size);
    /// FileDevice::tryClose (f_80108c90)
    bool TryClose(FileHandle* pHandle);

    const void* pVirtuals;
    u8 unk08[0x58 - 0x08];
    u8 isAvailable;   // +0x58: 1 when it takes calls
};
static_assert(offsetof(FileDevice, isAvailable) == 0x58);

/// sead::FileDeviceMgr
struct FileDeviceMgr {
    /// FileDeviceMgr::tryOpen: the path's device (by its drive) opens it (f_809d79d0)
    FileDevice* TryOpen(FileHandle* pHandle, const SafeString& path, s32 flag, u32 divSize);
};

/// The file device manager
__attribute__((weak)) extern FileDeviceMgr* const s_pFileDeviceMgr;

}  // namespace sead
