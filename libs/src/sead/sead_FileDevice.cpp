// sead's file handle and the parts of FileDevice the engine's loaders inline
#include "sead/sead_FileDevice.h"

namespace sead {

namespace {

/// The handle class's address point in its table
constexpr usize kVtableAddressPoint = 0x10;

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

FileDevice* FileDevice::TryOpen(FileHandle* pHandle, const SafeString& path, s32 flag, u32 divSize) {
    if (isAvailable != 1) return nullptr;
    TraceFilePath(path);
    pHandle->divSize = divSize;
    FileDevice* pDevice = DoOpen(pHandle, path, flag);
    pHandle->pDevice = pDevice;
    if (pDevice != nullptr) pHandle->pOriginalDevice = this;
    return pDevice;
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
            *pReadSize = total;
            return false;
        }
        total += readSize;
        if (readSize < part) break;
        pBuffer += readSize;
        size -= part;
    } while (size != 0);
    *pReadSize = total;
    return true;
}

}  // namespace sead
