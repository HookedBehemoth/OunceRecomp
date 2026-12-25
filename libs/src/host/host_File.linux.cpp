#include "host/host_File.h"

#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <new>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host_SystemError.h"
#include "host_WatchCallbacks.h"

namespace host {

namespace {

int ToDescriptor(intptr_t handle) { return static_cast<int>(handle); }

Error Check(int result) { return result != 0 ? GetLastSystemError() : Error::None; }

PathKind::Type ToType(mode_t mode) { return S_ISDIR(mode) ? PathKind::Type::Folder : PathKind::Type::File; }

bool IsLink(const char* pPath) {
    struct stat link;
    return lstat(pPath, &link) == 0 && S_ISLNK(link.st_mode);
}

}  // namespace

Result<File> File::Open(const char* pPath, OpenMode mode) {
    int flags = Has(mode, OpenMode::Write) ? (Has(mode, OpenMode::Read) ? O_RDWR : O_WRONLY) : O_RDONLY;
    if (Has(mode, OpenMode::Create)) flags |= O_CREAT;
    if (Has(mode, OpenMode::Exclusive)) flags |= O_CREAT | O_EXCL;
    if (Has(mode, OpenMode::Truncate)) flags |= O_TRUNC;
    const int descriptor = open(pPath, flags | O_CLOEXEC, 0644);
    if (descriptor < 0) return GetLastSystemError();
    File file(descriptor);
    struct stat status;
    if (fstat(descriptor, &status) == 0 && S_ISDIR(status.st_mode)) return Error::Access;
    return file;
}

File::~File() {
    if (m_Handle != kNone) close(ToDescriptor(m_Handle));
}

// (a buffer in memory that the page watch write-protects: the hook makes it writable first. A look may protect it again
// before the kernel's write, which then fails with EFAULT: made writable again and retried, a few times)
int64_t File::ReadAt(std::span<std::byte> buffer, uint64_t offset) {
    const KernelWriteCallback beforeWrite = GetKernelWriteCallback();
    if (beforeWrite && !buffer.empty()) beforeWrite(buffer.data(), buffer.size());
    size_t done = 0;
    int faults = 0;
    while (done < buffer.size()) {
        const std::span<std::byte> left = buffer.subspan(done);
        const ssize_t length = pread(ToDescriptor(m_Handle), left.data(), left.size(), static_cast<off_t>(offset + done));
        if (length < 0 && errno == EINTR) continue;
        if (length < 0 && errno == EFAULT && beforeWrite && faults++ < 16) {
            beforeWrite(left.data(), left.size());
            continue;
        }
        if (length < 0) return done != 0 ? static_cast<int64_t>(done) : static_cast<int64_t>(GetLastSystemError());
        if (length == 0) break;
        done += static_cast<size_t>(length);
        faults = 0;
    }
    return static_cast<int64_t>(done);
}

int64_t File::WriteAt(std::span<const std::byte> bytes, uint64_t offset) {
    size_t done = 0;
    while (done < bytes.size()) {
        const ssize_t length = pwrite(ToDescriptor(m_Handle), bytes.data() + done, bytes.size() - done, static_cast<off_t>(offset + done));
        if (length < 0 && errno == EINTR) continue;
        if (length <= 0) return static_cast<int64_t>(length < 0 ? GetLastSystemError() : Error::Failed);
        done += static_cast<size_t>(length);
    }
    return static_cast<int64_t>(done);
}

int64_t File::GetSize() const {
    struct stat status;
    return fstat(ToDescriptor(m_Handle), &status) != 0 ? static_cast<int64_t>(GetLastSystemError()) : static_cast<int64_t>(status.st_size);
}

Error File::Resize(uint64_t size) { return Check(ftruncate(ToDescriptor(m_Handle), static_cast<off_t>(size))); }

Error File::Flush() {
    return fdatasync(ToDescriptor(m_Handle)) != 0 && errno != EINVAL ? GetLastSystemError() : Error::None;
}

File::Lock File::TryLock() {
    if (flock(ToDescriptor(m_Handle), LOCK_EX | LOCK_NB) == 0) return Lock::Taken;
    return errno == EWOULDBLOCK ? Lock::Held : Lock::NotSupported;
}

void File::ExpectRandomReads() { posix_fadvise(ToDescriptor(m_Handle), 0, 0, POSIX_FADV_RANDOM); }

std::span<const std::byte> File::MapForever() {
    const int64_t size = GetSize();
    if (size <= 0) return {};
    void* pBytes = mmap(nullptr, static_cast<size_t>(size), PROT_READ, MAP_SHARED, ToDescriptor(m_Handle), 0);
    if (pBytes == MAP_FAILED) return {};
    return {static_cast<const std::byte*>(pBytes), static_cast<size_t>(size)};
}

PathKind GetPathKind(const char* pPath, Error* pError) {
    struct stat status;
    const Error error = Check(stat(pPath, &status));
    if (pError) *pError = error;
    return {error != Error::None ? PathKind::Type::None : ToType(status.st_mode), IsLink(pPath)};
}

Error MakeFolder(const char* pPath) { return Check(mkdir(pPath, 0755)); }
Error RemoveFolder(const char* pPath) { return Check(rmdir(pPath)); }
Error RemoveFile(const char* pPath) { return Check(unlink(pPath)); }
Error Rename(const char* pFrom, const char* pTo, Replace replace) {
    return Check(replace == Replace::Yes ? rename(pFrom, pTo) : renameat2(AT_FDCWD, pFrom, AT_FDCWD, pTo, RENAME_NOREPLACE));
}
Error ChangeFolder(const char* pPath) { return Check(chdir(pPath)); }
Error GetRealPath(const char* pPath, char* pOut, size_t capacity) {
    char path[PATH_MAX];
    if (!realpath(pPath, path)) return GetLastSystemError();
    return std::snprintf(pOut, capacity, "%s", path) < static_cast<int>(capacity) ? Error::None : Error::Invalid;
}
Error FlushFolder(const char* pPath) {
    const int descriptor = open(pPath, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (descriptor < 0) return GetLastSystemError();
    const Error error = fsync(descriptor) != 0 && errno != EINVAL ? GetLastSystemError() : Error::None;   // (a file system without it)
    close(descriptor);
    return error;
}

struct Folder::State {
    DIR* pFolder;
    char path[PATH_MAX];
};

Result<Folder> Folder::Open(const char* pPath) {
    State* pState = new (std::nothrow) State{};
    if (!pState) return Error::NoMemory;
    Folder folder(pState);
    std::snprintf(pState->path, sizeof(pState->path), "%s", pPath);
    size_t length = std::strlen(pState->path);
    while (length > 1 && pState->path[length - 1] == '/') pState->path[--length] = 0;
    pState->pFolder = opendir(pState->path);
    if (!pState->pFolder) return GetLastSystemError();
    return folder;
}

Folder::~Folder() {
    if (!m_pState) return;
    if (m_pState->pFolder) closedir(m_pState->pFolder);
    delete m_pState;
}

bool Folder::Next(FolderEntry* pOut) {
    for (;;) {
        errno = 0;
        const dirent* pEntry = readdir(m_pState->pFolder);
        if (!pEntry) {
            m_Error = GetLastSystemError();
            return false;
        }
        if (std::strcmp(pEntry->d_name, ".") == 0 || std::strcmp(pEntry->d_name, "..") == 0) continue;
        *pOut = {};
        std::snprintf(pOut->name, sizeof(pOut->name), "%s", pEntry->d_name);
        char path[PATH_MAX + 260];
        std::snprintf(path, sizeof(path), "%s/%s", m_pState->path, pEntry->d_name);
        struct stat status;
        if (stat(path, &status) == 0) {
            pOut->kind.type = ToType(status.st_mode);
            if (pOut->kind.type == PathKind::Type::File) pOut->size = static_cast<uint64_t>(status.st_size);
        } else {   // (a link to nothing)
            pOut->kind.type = pEntry->d_type == DT_DIR ? PathKind::Type::Folder : PathKind::Type::File;
        }
        pOut->kind.isLink = IsLink(path);
        return true;
    }
}

}  // namespace host
