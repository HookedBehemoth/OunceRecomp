#pragma once

#include "engine/engine_Boundary.h"
#include <cstddef>

#include "nn/types.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_SafeString.h"

// sead's files as the engine's loaders open and read them: the handle (on the loader's stack), FileDevice's open and
// read (tryOpen, tryRead, the handle's destructor) and FileDeviceMgr's open by the path's drive. The devices' own
// functions (their virtual functions, the close) are the game's

namespace sead {

class FileDevice;

/// The file handle class's table of virtual functions (its address point is 0x10 bytes in)
extern unsigned char pFileHandleVtable[];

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
    /// FileHandle::getFileSize (f_809d9c50): the device's answer, 0 with no device or one not taking calls
    GUEST_REPLACE() u32 GetFileSize();

    const void* pVirtuals;                 // +0x00
    FileDevice* pDevice = nullptr;         // +0x08: the device that opened the file
    FileDevice* pOriginalDevice = nullptr; // +0x10: the device asked (it closes the file)
    u8 handleBuffer[0x20] = {};            // +0x18: the device's
    u32 divSize = 0;                       // +0x38: the largest read at once (0: no limit)
    u8 reserved3c[4];
};
static_assert(NN_OFFSETOF(FileHandle, pOriginalDevice) == 0x10);
static_assert(NN_OFFSETOF(FileHandle, divSize) == 0x38);
static_assert(sizeof(FileHandle) == 0x40);

/// The read-only open flag (the others write)
constexpr s32 cFileOpenFlag_ReadOnly = 0;

/// sead::TListNode<FileDevice*>: a device's link in the manager's list
struct FileDeviceListNode : ListNode {
    FileDevice* pData;  // +0x10
    void* pList;        // +0x18
};
static_assert(sizeof(FileDeviceListNode) == 0x20);

/// sead::FileDevice, the file devices' root as the game made it (abstract: its other slots are pure): its run-time cast
class GUEST_CLASS(vt_sead_file_device, vt_sead_nin_file_device, vt_sead_main_file_device, vt_sead_file_device_c) FileDeviceRoot {
public:
    /// The device as the class of the type object (a guarded static of the game's: the cast compares its address), that
    /// class or one derived from it, else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
};

/// sead::FileDevice: its fields the engine's code reads; its virtual functions are the game's (the game's device
/// classes: none derives from another as their tables show)
class GUEST_CLASS(vt_sead_nin_file_device, vt_sead_main_file_device, vt_sead_file_device_c) FileDevice : public FileDeviceRoot {
public:
    FileDevice() = delete;

    /// FileDevice::tryOpen (f_80108a40, also inlined): the device that opened the file (also the handle's), or null;
    /// none without a handle, and an open other than read-only only on a writable device
    GUEST_REPLACE() FileDevice* TryOpen(FileHandle* pHandle, const SafeString& path, s32 flag, u32 divSize);
    /// FileDevice::tryRead as the engine inlines it: at most divSize at once, until a read comes back short
    bool TryRead(u32* pReadSize, FileHandle* pHandle, u8* pBuffer, u32 size);

    /// FileDevice::tryIsExistFile: whether a file of the path exists; false when the device does not take calls or
    /// could not tell (`pIsExist` is as it was)
    GUEST_REPLACE() bool TryIsExistFile(bool* pIsExist, const SafeString& path);

    // ---- the game's ----

    /// Whether it opens files other than read-only (? asked on every open, used only for such an open; the content
    /// device's reads a byte of the file device manager)
    GUEST_VIRTUAL(0x20) bool IsWritable();
    /// Whether the handle is this device's
    GUEST_VIRTUAL(0x48) bool IsMatchDevice(const FileHandle* pHandle);
    /// The file opened, the device that opened it or null
    GUEST_VIRTUAL(0x68) FileDevice* DoOpen(FileHandle* pHandle, const SafeString& path, s32 flag);
    /// One read
    GUEST_VIRTUAL(0x90) bool DoRead(u32* pReadSize, FileHandle* pHandle, u8* pBuffer, u32 size);
    /// The open file's size
    GUEST_VIRTUAL(0xb8) bool DoGetFileSize(u32* pSize, FileHandle* pHandle);
    GUEST_VIRTUAL(0xc0) bool DoIsExistFile(bool* pIsExist, const SafeString& path);
    /// FileDevice::tryClose (f_80108c90)
    GUEST_CALL() bool TryClose(FileHandle* pHandle);

    const void* pVirtuals;
    FileDeviceListNode listNode;  // +0x08: in the manager's list
    FixedSafeString<32> driveName;  // +0x28: what a path names before "://"
    u8 isAvailable;  // +0x58: bit 0 when it takes calls
};
static_assert(NN_OFFSETOF(FileDevice, driveName) == 0x28);
static_assert(NN_OFFSETOF(FileDevice, isAvailable) == 0x58);

/// sead::FileDeviceMgr: its device list and its default device
struct FileDeviceMgr {
    FileDeviceMgr() = delete;

    /// FileDeviceMgr::tryOpen (f_809d79d0): the path's device (by its drive) opens the path without its drive
    GUEST_REPLACE() FileDevice* TryOpen(FileHandle* pHandle, const SafeString& path, s32 flag, u32 divSize);
    /// FileDeviceMgr::findDeviceFromPath (f_809d7b00): the device the path's drive names (none when no device has
    /// that drive), the default device for a path without one; with a device, the path without its drive written
    GUEST_REPLACE() FileDevice* FindDeviceFromPath(const SafeString& path, BufferedSafeString* pNoDrivePath);
    /// FileDeviceMgr::getDriveName (f_809d7c10): what the path has before "://" (empty and false without it)
    GUEST_REPLACE() static bool GetDriveName(BufferedSafeString* pDriveName, const SafeString& path);
    /// FileDeviceMgr::getPathWithoutDrive (f_80524c50): the path after "://", the whole path without it
    GUEST_REPLACE() static void GetPathWithoutDrive(BufferedSafeString* pNoDrivePath, const SafeString& path);

    ListNode deviceList;        // +0x00: the devices (FileDevice::listNode)
    s32 deviceCount;            // +0x10
    u8 reserved14[4];
    FileDevice* pDefaultDevice;  // +0x18: a path's without a drive
};
static_assert(NN_OFFSETOF(FileDeviceMgr, pDefaultDevice) == 0x18);

/// The file device manager
extern FileDeviceMgr* const s_pFileDeviceMgr;

}  // namespace sead
