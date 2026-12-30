#include "host/host_File.h"

#include <cstdio>
#include <cstring>
#include <cwchar>
#include <new>

#include "host_SystemError.h"
#include "host_Windows.h"

// A path is UTF-8 with '/' (Win32 takes either separator) and becomes UTF-16 at each call.
namespace host {

namespace {

constexpr DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
constexpr DWORD kMostAtOnce = 0x40000000;

HANDLE ToHandle(intptr_t handle) { return reinterpret_cast<HANDLE>(handle); }

Error Check(BOOL isDone) { return isDone ? Error::None : GetLastSystemError(); }

OVERLAPPED ToOverlapped(uint64_t offset) {
    OVERLAPPED overlapped{};
    overlapped.Offset = static_cast<DWORD>(offset);
    overlapped.OffsetHigh = static_cast<DWORD>(offset >> 32);
    return overlapped;
}

DWORD ToLength(size_t size) { return size > kMostAtOnce ? kMostAtOnce : static_cast<DWORD>(size); }

PathKind::Type ToType(DWORD attributes) {
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ? PathKind::Type::Folder : PathKind::Type::File;
}

/// False: it was not read-only, or stays so
bool ClearReadOnly(const wchar_t* pPath) {
    const DWORD attributes = GetFileAttributesW(pPath);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0 && SetFileAttributesW(pPath, attributes & ~DWORD{FILE_ATTRIBUTE_READONLY});
}

DWORD ToDisposition(OpenMode mode) {
    if (Has(mode, OpenMode::Exclusive)) return CREATE_NEW;
    if (Has(mode, OpenMode::Create)) return Has(mode, OpenMode::Truncate) ? CREATE_ALWAYS : OPEN_ALWAYS;
    return Has(mode, OpenMode::Truncate) ? TRUNCATE_EXISTING : OPEN_EXISTING;
}

}  // namespace

Result<File> File::Open(const char* pPath, OpenMode mode) {
    const WidePath path(pPath);
    if (!path.isValid) return Error::NotFound;
    const DWORD access = (Has(mode, OpenMode::Read) ? GENERIC_READ : 0) | (Has(mode, OpenMode::Write) ? GENERIC_WRITE : 0);
    const HANDLE handle =
        CreateFileW(path.text, access != 0 ? access : GENERIC_READ, kShareAll, nullptr, ToDisposition(mode), FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) return File(reinterpret_cast<intptr_t>(handle));
    const Error error = GetLastSystemError();
    // (CreateFile refuses a folder with access denied, as Linux' open of one for writing)
    const DWORD attributes = GetFileAttributesW(path.text);
    return attributes != INVALID_FILE_ATTRIBUTES && ToType(attributes) == PathKind::Type::Folder ? Error::Access : error;
}

File::~File() {
    if (m_Handle != kNone) CloseHandle(ToHandle(m_Handle));
}

int64_t File::ReadAt(std::span<std::byte> buffer, uint64_t offset) {
    size_t done = 0;
    while (done < buffer.size()) {
        OVERLAPPED at = ToOverlapped(offset + done);
        DWORD length = 0;
        if (!ReadFile(ToHandle(m_Handle), buffer.data() + done, ToLength(buffer.size() - done), &length, &at)) {
            if (GetLastError() == ERROR_HANDLE_EOF) break;
            return done != 0 ? static_cast<int64_t>(done) : static_cast<int64_t>(GetLastSystemError());
        }
        if (length == 0) break;
        done += length;
    }
    return static_cast<int64_t>(done);
}

int64_t File::WriteAt(std::span<const std::byte> bytes, uint64_t offset) {
    size_t done = 0;
    while (done < bytes.size()) {
        OVERLAPPED at = ToOverlapped(offset + done);
        DWORD length = 0;
        if (!WriteFile(ToHandle(m_Handle), bytes.data() + done, ToLength(bytes.size() - done), &length, &at)) {
            return static_cast<int64_t>(GetLastSystemError());
        }
        if (length == 0) return static_cast<int64_t>(Error::Failed);
        done += length;
    }
    return static_cast<int64_t>(done);
}

int64_t File::GetSize() const {
    LARGE_INTEGER size;
    return GetFileSizeEx(ToHandle(m_Handle), &size) ? static_cast<int64_t>(size.QuadPart) : static_cast<int64_t>(GetLastSystemError());
}

Error File::Resize(uint64_t size) {
    FILE_END_OF_FILE_INFO info;
    info.EndOfFile.QuadPart = static_cast<LONGLONG>(size);
    return Check(SetFileInformationByHandle(ToHandle(m_Handle), FileEndOfFileInfo, &info, sizeof(info)));
}

Error File::Flush() {
    return FlushFileBuffers(ToHandle(m_Handle)) || GetLastError() == ERROR_INVALID_HANDLE ? Error::None : GetLastSystemError();
}

File::Lock File::TryLock() {
    OVERLAPPED at{};
    if (LockFileEx(ToHandle(m_Handle), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, MAXDWORD, MAXDWORD, &at)) return Lock::Taken;
    const DWORD error = GetLastError();
    return error == ERROR_LOCK_VIOLATION || error == ERROR_IO_PENDING ? Lock::Held : Lock::NotSupported;
}

void File::ExpectRandomReads() {}   // (a hint only: Windows takes it at the open, FILE_FLAG_RANDOM_ACCESS)

std::span<const std::byte> File::MapForever() {
    const int64_t size = GetSize();
    if (size <= 0) return {};
    const ScopedHandle mapping(CreateFileMappingW(ToHandle(m_Handle), nullptr, PAGE_READONLY, 0, 0, nullptr));
    if (!mapping) return {};
    const void* pBytes = MapViewOfFile(mapping.Get(), FILE_MAP_READ, 0, 0, 0);   // (the view keeps the mapping)
    if (!pBytes) return {};
    return {static_cast<const std::byte*>(pBytes), static_cast<size_t>(size)};
}

/// A symbolic link or a junction. Other reparse points are the files and folders themselves (OneDrive's, compressed ones)
static bool IsLinkTag(DWORD tag) { return tag == IO_REPARSE_TAG_SYMLINK || tag == IO_REPARSE_TAG_MOUNT_POINT; }
static bool IsLink(const wchar_t* pPath) {
    const ScopedHandle self(CreateFileW(pPath, 0, kShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    FILE_ATTRIBUTE_TAG_INFO info;
    // (one that cannot be asked counts as a link: a link's target is never deleted for a folder)
    return !self || !GetFileInformationByHandleEx(self.Get(), FileAttributeTagInfo, &info, sizeof(info)) || IsLinkTag(info.ReparseTag);
}

PathKind GetPathKind(const char* pPath, Error* pError) {
    const WidePath path(pPath);
    const DWORD attributes = path.isValid ? GetFileAttributesW(path.text) : INVALID_FILE_ATTRIBUTES;
    if (pError) *pError = attributes != INVALID_FILE_ATTRIBUTES ? Error::None : path.isValid ? GetLastSystemError() : Error::NotFound;
    if (attributes == INVALID_FILE_ATTRIBUTES) return {};
    if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) return {ToType(attributes), false};
    const bool isLink = IsLink(path.text);
    // (followed: a link to nothing is nothing, as stat's answer on Linux)
    const ScopedHandle target(CreateFileW(path.text, 0, kShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (!target) {
        if (pError) *pError = GetLastSystemError();
        return {PathKind::Type::None, isLink};
    }
    BY_HANDLE_FILE_INFORMATION info;
    return {ToType(GetFileInformationByHandle(target.Get(), &info) ? info.dwFileAttributes : attributes), isLink};
}

Error MakeFolder(const char* pPath) {
    const WidePath path(pPath);
    return path.isValid ? Check(CreateDirectoryW(path.text, nullptr)) : Error::NotFound;
}
Error RemoveFolder(const char* pPath) {
    const WidePath path(pPath);
    return path.isValid ? Check(RemoveDirectoryW(path.text)) : Error::NotFound;
}
Error RemoveFile(const char* pPath) {
    const WidePath path(pPath);
    if (!path.isValid) return Error::NotFound;
    return Check(DeleteFileW(path.text) || (GetLastError() == ERROR_ACCESS_DENIED && ClearReadOnly(path.text) && DeleteFileW(path.text)));
}
Error Rename(const char* pFrom, const char* pTo, Replace replace) {
    const WidePath from(pFrom), to(pTo);
    if (!from.isValid || !to.isValid) return Error::NotFound;
    constexpr int kTries = 60;   // (a virus scanner or a sync program holds a file for a moment)
    constexpr DWORD kPauseMs = 50;
    for (int i = 1;; ++i) {
        if (MoveFileExW(from.text, to.text, (replace == Replace::Yes ? MOVEFILE_REPLACE_EXISTING : 0) | MOVEFILE_WRITE_THROUGH)) return Error::None;
        const DWORD error = GetLastError();
        if (i == kTries || replace == Replace::No || (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION && error != ERROR_LOCK_VIOLATION)) return ToError(error);
        const DWORD attributes = GetFileAttributesW(to.text);
        if (attributes != INVALID_FILE_ATTRIBUTES && ToType(attributes) == PathKind::Type::Folder) return Error::Access;
        if (error != ERROR_ACCESS_DENIED || !ClearReadOnly(to.text)) Sleep(kPauseMs);
    }
}
Error ChangeFolder(const char* pPath) {
    const WidePath path(pPath);
    return path.isValid ? Check(SetCurrentDirectoryW(path.text)) : Error::NotFound;
}
Error GetRealPath(const char* pPath, char* pOut, size_t capacity) {
    const WidePath path(pPath);
    if (!path.isValid) return Error::NotFound;
    const ScopedHandle file(CreateFileW(path.text, 0, kShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (!file) return GetLastSystemError();
    wchar_t full[kPathMax];
    const DWORD length = GetFinalPathNameByHandleW(file.Get(), full, static_cast<DWORD>(kPathMax), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (length == 0) return GetLastSystemError();
    if (length >= kPathMax) return Error::Invalid;
    // (it comes with the prefix \\?\ or \\?\UNC\ : WidePath puts it back where it is needed)
    const bool isShare = std::wcsncmp(full, L"\\\\?\\UNC\\", 8) == 0;
    if (isShare) full[6] = L'\\';
    const wchar_t* pText = isShare ? full + 6 : std::wcsncmp(full, L"\\\\?\\", 4) == 0 ? full + 4 : full;
    return ToNarrow(pText, pOut, capacity) != 0 ? Error::None : Error::Invalid;
}
Error FlushFolder(const char*) { return Error::None; }   // (MOVEFILE_WRITE_THROUGH, and NTFS keeps the order of its own changes)

struct Folder::State {
    HANDLE search;
    WIN32_FIND_DATAW found;
    bool isFirst;   ///< `found` holds an entry that Next has not given yet
    char path[kPathMax];
};

Result<Folder> Folder::Open(const char* pPath) {
    char pattern[kPathMax];
    size_t length = std::strlen(pPath);
    while (length > 1 && (pPath[length - 1] == '/' || pPath[length - 1] == '\\')) --length;
    if (length + 3 > sizeof(pattern)) return Error::Invalid;
    std::memcpy(pattern, pPath, length);
    std::memcpy(pattern + length, "/*", 3);
    const WidePath path(pattern);
    if (!path.isValid) return Error::NotFound;
    State* pState = new (std::nothrow) State{};
    if (!pState) return Error::NoMemory;
    pState->search = FindFirstFileExW(path.text, FindExInfoBasic, &pState->found, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (pState->search == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        delete pState;
        return error == ERROR_DIRECTORY ? Error::Access : ToError(error);
    }
    pState->isFirst = true;
    std::memcpy(pState->path, pPath, length);   // (zeroed: it ends there)
    return Folder(pState);
}

Folder::~Folder() {
    if (!m_pState) return;
    FindClose(m_pState->search);
    delete m_pState;
}

/// The type and size of what a link names, as stat's on Linux: the entry's own size is 0. One to nothing stays as it is
static void FollowLink(const char* pFolder, FolderEntry* pEntry) {
    char text[kPathMax + sizeof(pEntry->name)];
    std::snprintf(text, sizeof(text), "%s/%s", pFolder, pEntry->name);
    const WidePath path(text);
    if (!path.isValid) return;
    const ScopedHandle target(CreateFileW(path.text, 0, kShareAll, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    BY_HANDLE_FILE_INFORMATION info;
    if (!target || !GetFileInformationByHandle(target.Get(), &info)) return;
    pEntry->kind.type = ToType(info.dwFileAttributes);
    pEntry->size = pEntry->kind.type == PathKind::Type::File ? static_cast<uint64_t>(info.nFileSizeHigh) << 32 | info.nFileSizeLow : 0;
}

bool Folder::Next(FolderEntry* pOut) {
    const WIN32_FIND_DATAW& found = m_pState->found;
    while (std::exchange(m_pState->isFirst, false) || FindNextFileW(m_pState->search, &m_pState->found)) {
        if (std::wcscmp(found.cFileName, L".") == 0 || std::wcscmp(found.cFileName, L"..") == 0) continue;
        *pOut = {};
        ToNarrow(found.cFileName, pOut->name, sizeof(pOut->name));
        pOut->kind.type = ToType(found.dwFileAttributes);
        if (pOut->kind.type == PathKind::Type::File) pOut->size = static_cast<uint64_t>(found.nFileSizeHigh) << 32 | found.nFileSizeLow;
        pOut->kind.isLink = (found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 && IsLinkTag(found.dwReserved0);
        if (pOut->kind.isLink) FollowLink(m_pState->path, pOut);
        return true;
    }
    const DWORD error = GetLastError();
    if (error != ERROR_NO_MORE_FILES) m_Error = ToError(error);
    return false;
}

}  // namespace host
