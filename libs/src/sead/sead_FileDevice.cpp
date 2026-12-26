// sead's file handle, FileDevice's open and read, and FileDeviceMgr's open by the path's drive
#include "sead/sead_FileDevice.h"

namespace sead {

namespace {

/// The handle class's address point in its table
constexpr usize kVtableAddressPoint = 0x10;

/// What ends a path's drive
constexpr char kDriveSeparator[] = "://";
constexpr s32 kDriveSeparatorLength = sizeof(kDriveSeparator) - 1;
/// A drive name's longest (with its end)
constexpr s32 kDriveNameSize = 32;
/// A path's longest without its drive (with its end)
constexpr s32 kPathSize = 0x100;

}  // namespace

FileHandle::FileHandle() : pVirtuals(pFileHandleVtable + kVtableAddressPoint) {}

FileHandle::~FileHandle() {
    pVirtuals = pFileHandleVtable + kVtableAddressPoint;
    if (pOriginalDevice != nullptr) pOriginalDevice->TryClose(this);
}

bool FileHandle::TryRead(u32* pReadSize, u8* pBuffer, u32 size) {
    if (pDevice == nullptr) return false;
    return pDevice->TryRead(pReadSize, this, pBuffer, size);
}

u32 FileHandle::GetFileSize() {
    if (pDevice == nullptr) return 0;
    u32 size = 0;
    if (pDevice->isAvailable == 1) pDevice->DoGetFileSize(&size, this);
    return size;
}

FileDevice* FileDevice::TryOpen(FileHandle* pHandle, const SafeString& path, s32 flag, u32 divSize) {
    if (pHandle == nullptr || (isAvailable & 1) == 0) return nullptr;
    const bool isWritable = IsWritable();
    if (flag != cFileOpenFlag_ReadOnly && !isWritable) return nullptr;
    pHandle->divSize = divSize;
    FileDevice* pDevice = DoOpen(pHandle, path, flag);
    pHandle->pDevice = pDevice;
    if (pDevice != nullptr) pHandle->pOriginalDevice = this;
    return pDevice;
}

bool FileDevice::TryIsExistFile(bool* pIsExist, const SafeString& path) {
    if (pIsExist == nullptr || (isAvailable & 1) == 0) return false;
    return DoIsExistFile(pIsExist, path);
}

bool FileDevice::TryRead(u32* pReadSize, FileHandle* pHandle, u8* pBuffer, u32 size) {
    if (isAvailable != 1) return false;
    const bool isMatch = IsMatchDevice(pHandle);
    if (pBuffer == nullptr || !isMatch) return false;
    if (pHandle->divSize == 0) return DoRead(pReadSize, pHandle, pBuffer, size);
    u32 total = 0;
    do {
        u32 readSize = 0;
        // (a signed comparison in the engine)
        const u32 part = static_cast<s32>(size) < static_cast<s32>(pHandle->divSize) ? size : pHandle->divSize;
        if (!DoRead(&readSize, pHandle, pBuffer, part)) {
            if (pReadSize != nullptr) *pReadSize = total;
            return false;
        }
        total += readSize;
        if (readSize < part) break;
        pBuffer += readSize;
        size -= part;
    } while (size != 0);
    if (pReadSize != nullptr) *pReadSize = total;
    return true;
}

FileDevice* FileDeviceMgr::TryOpen(FileHandle* pHandle, const SafeString& path, s32 flag, u32 divSize) {
    FixedSafeString<kPathSize> noDrivePath;
    FileDevice* pDevice = FindDeviceFromPath(path, &noDrivePath);
    if (pDevice == nullptr) return nullptr;
    noDrivePath.terminate();
    return pDevice->TryOpen(pHandle, noDrivePath, flag, divSize);
}

FileDevice* FileDeviceMgr::FindDeviceFromPath(const SafeString& path, BufferedSafeString* pNoDrivePath) {
    FixedSafeString<kDriveNameSize> driveName;
    FileDevice* pDevice = nullptr;
    if (!GetDriveName(&driveName, path)) {
        pDevice = pDefaultDevice;
    } else {
        driveName.terminate();
        for (ListNode* pNode = deviceList.next;; pNode = pNode->next) {
            if (pNode == &deviceList) return nullptr;
            FileDevice* pListed = static_cast<FileDeviceListNode*>(pNode)->pData;
            pListed->driveName.terminate();
            if (pListed->driveName.isEqual(driveName)) {
                pDevice = pListed;
                break;
            }
        }
    }
    if (pDevice != nullptr && pNoDrivePath != nullptr) GetPathWithoutDrive(pNoDrivePath, path);
    return pDevice;
}

bool FileDeviceMgr::GetDriveName(BufferedSafeString* pDriveName, const SafeString& path) {
    pDriveName->clear();
    const s32 index = path.findIndex(SafeString(kDriveSeparator));
    if (index == -1) return false;
    pDriveName->copy(path.cstr(), index);
    return true;
}

void FileDeviceMgr::GetPathWithoutDrive(BufferedSafeString* pNoDrivePath, const SafeString& path) {
    pNoDrivePath->clear();
    const s32 index = path.findIndex(SafeString(kDriveSeparator));
    if (index == -1) {
        pNoDrivePath->copyAt(0, path);
    } else {
        pNoDrivePath->copyAt(0, path.getPart(index + kDriveSeparatorLength));
    }
}

}  // namespace sead
