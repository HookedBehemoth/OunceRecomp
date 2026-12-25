#include "nn/fs/fs_File.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>
#include <utility>

#include "fs_HandleTable.h"
#include "fs_Paths.h"
#include "host/host_Clock.h"
#include "host/host_File.h"
#include "host/host_Mutex.h"
#include "host/host_Settings.h"
#include "host/host_Thread.h"
#include "ounce/ounce_SettingKeys.h"

extern "C" {
int hos_scene_watched(void);   // (bench.c: a benchmark's scene has settled once nothing streams)
void hos_scene_fs_read(void);
// A read writes the game's memory without a fault, so who watches or uploads that memory is told before and after
void nvn_pool_file_read(uint64_t address, uint64_t size, int isDone);             // (vk_MemoryPool.cpp)
void texwatch_kernel_write(uint64_t address, uint64_t size, const char* pWhat);   // (texwatch.c)
void texwatch_kernel_write_done(void);
}

namespace nn::fs {

namespace {

namespace setting = ounce::setting;
using namespace detail;

struct OpenedFile {
    host::File file;
    char path[0x302];   ///< the game's, for the log
    std::shared_ptr<SaveJournal> pJournal;   ///< a save's
    std::string rest;                        ///< its path there
    bool isForWriting;
    bool isStaged;   ///< `file` is the staged one: from the first change on

    /// Before a change; what stays of the file as it is
    host::Error Stage(u64 keptSize) {
        if (isStaged) return host::Error::None;
        host::Result<host::File> staged = pJournal->ChangeFile(rest, keptSize);
        if (!staged) return staged.GetError();
        file = std::move(*staged);
        isStaged = true;
        return host::Error::None;
    }
};
constinit HandleTable<OpenedFile> s_Files;

bool IsBuffer(const void* pBuffer, u64 size) {
    const u64 address = reinterpret_cast<u64>(pBuffer);
    return address >= 0x10000 && size <= ~address;
}

/// fs.overlay=<folder> (a test's): a file found there is read in place of the game's own
bool FindInOverlay(const GuestPath& path, HostPath* pOut) {
    const char* pOverlay = host::GetSettings().Get(setting::FS_OVERLAY);
    if (*pOverlay == 0) return false;
    // (a run on the game's own files in its place would be another test)
    static const bool s_IsFolder = host::GetPathKind(pOverlay).type == host::PathKind::Type::Folder;
    if (!s_IsFolder) host::Fatal("fs: fs.overlay=%s is not a folder", pOverlay);
    HostPath found;
    if (!found.Set(pOverlay, path.GetRest()) || !host::GetPathKind(found.text)) return false;
    *pOut = found;
    return true;
}

/// fs.delay_ms=<ms>[,<after s>] (an experiment): slower reads
struct ReadDelay {
    s64 ns, fromNs;

    ReadDelay() {
        const char* pText = host::GetSettings().Get(setting::FS_DELAY);
        const char* pAfter = std::strchr(pText, ',');
        ns = static_cast<s64>(std::atof(pText) * 1e6);
        fromNs = host::NowNs() + (pAfter ? static_cast<s64>(std::atof(pAfter + 1) * 1e9) : 0);
    }
    void Wait(const OpenedFile& file, s64 offset, u64 size) const {
        if (ns == 0 || host::NowNs() < fromNs) return;
        if (IsLogging()) host::Log("fs: read %s at %lld, %llu bytes", file.path, static_cast<long long>(offset), static_cast<unsigned long long>(size));
        host::SleepNs(ns);
    }
};

/// fs.watch=<lo hex>:<hi hex> (debugging): the reads into that part of the memory
struct WatchedMemory {
    unsigned long long low = 0, high = 0;

    WatchedMemory() {
        if (std::sscanf(host::GetSettings().Get(setting::FS_WATCH), "%llx:%llx", &low, &high) != 2) low = high = 0;
    }
    void Note(const OpenedFile& file, s64 offset, u64 address, u64 size) const {
        if (address >= high || address + size <= low) return;
        host::Log("fs: read into watched memory: %s at %lld, %llu bytes to %#llx", file.path, static_cast<long long>(offset),
                  static_cast<unsigned long long>(size), static_cast<unsigned long long>(address));
    }
};

/// How much was read
u64 ReadAt(FileHandle handle, s64 offset, void* pBuffer, u64 size) {
    static const ReadDelay s_Delay;
    static const WatchedMemory s_Watched;
    OpenedFile& file = s_Files.Get(handle.value);
    if (offset < 0 || !IsBuffer(pBuffer, size)) return 0;
    if (hos_scene_watched() != 0) hos_scene_fs_read();
    s_Delay.Wait(file, offset, size);
    const u64 address = reinterpret_cast<u64>(pBuffer);
    texwatch_kernel_write(address, size, file.path);
    nvn_pool_file_read(address, size, 0);
    s64 count = 0;
    const auto readAll = [&] {
        count = file.file.ReadAt(std::span(static_cast<std::byte*>(pBuffer), size), static_cast<u64>(offset));
        if (count < 0 || !file.pJournal) return count < 0 ? static_cast<host::Error>(count) : host::Error::None;
        // (a disk's error in the middle gives what was read before it: less than there is)
        const s64 fileSize = file.file.GetSize();
        if (fileSize < 0) return static_cast<host::Error>(fileSize);
        return count < std::min(static_cast<s64>(size), fileSize - offset) ? host::Error::Failed : host::Error::None;
    };
    if (file.pJournal) ReadSave(file.path, readAll);
    else if (const host::Error error = readAll(); error != host::Error::None) host::Log("fs: %s cannot be read: %s", file.path, host::GetErrorText(error));
    nvn_pool_file_read(address, size, 1);
    texwatch_kernel_write_done();
    const u64 read = count > 0 ? static_cast<u64>(count) : 0;
    s_Watched.Note(file, offset, address, read);
    return read;
}

}  // namespace

u32 OpenFile(FileHandle* pOutHandle, const char* pPath, int mode) {
    const GuestPath path(pPath);
    Resolved resolved;
    if (!Resolve(path, &resolved)) {
        host::Log("fs: OpenFile(%s): unknown mount", path.GetText());
        return kResultPathNotFound;
    }
    const bool isForWriting = (mode & (OpenMode_Write | OpenMode_AllowAppend)) != 0;
    const std::shared_ptr<SaveJournal>& pJournal = resolved.pJournal;
    if (isForWriting && !pJournal) return kResultPathNotFound;
    if (!isForWriting && FindInOverlay(path, &resolved.path)) host::Log("fs: OpenFile(%s): from the overlay", path.GetText());
    host::Result<host::File> file = host::Error::NotFound;
    if (pJournal) {
        const host::Error error = ReadSave(path.GetText(), [&] {
            std::string place;
            host::Error why;
            const host::PathKind::Type type = pJournal->Find(resolved.rest, &place, &why);
            if (type == host::PathKind::Type::None) return why;
            if (type == host::PathKind::Type::Folder) return host::Error::NotFound;
            file = host::File::Open(place.c_str(), host::OpenMode::Read);
            std::byte first[1];
            const s64 count = file ? file->ReadAt(first, 0) : static_cast<s64>(file.GetError());
            return count < 0 ? static_cast<host::Error>(count) : host::Error::None;
        });
        if (error != host::Error::None) file = error;
    } else {
        file = host::File::Open(resolved.path.text, host::OpenMode::Read);
    }
    if (IsLogging()) host::Log("fs: OpenFile(%s, mode %d)%s", path.GetText(), mode, file ? "" : ": not opened");
    if (!file) return pJournal ? ToResult(file.GetError(), path.GetText(), *pJournal) : kResultPathNotFound;
    OpenedFile* pFile = new OpenedFile{std::move(*file), {}, pJournal, resolved.rest, isForWriting, false};
    if (isForWriting) pJournal->AddOpenFiles(1);
    std::snprintf(pFile->path, sizeof(pFile->path), "%s", path.GetText());
    pOutHandle->value = s_Files.Add(pFile);
    return 0;
}
void CloseFile(FileHandle handle) {
    OpenedFile& file = s_Files.Get(handle.value);
    const std::shared_ptr<SaveJournal> pJournal = file.isForWriting ? file.pJournal : nullptr;
    s_Files.Delete(handle.value);
    if (pJournal) pJournal->AddOpenFiles(-1);
}

u32 ReadFile(FileHandle handle, s64 offset, void* pBuffer, u64 size) { return ReadAt(handle, offset, pBuffer, size) == size ? 0 : kResultOutOfRange; }
u32 ReadFile(u64* pOutRead, FileHandle handle, s64 offset, void* pBuffer, u64 size) {
    *pOutRead = ReadAt(handle, offset, pBuffer, size);
    return 0;
}
u32 ReadFile(u64* pOutRead, FileHandle handle, s64 offset, void* pBuffer, u64 size, const ReadOption&) {
    return ReadFile(pOutRead, handle, offset, pBuffer, size);
}

u32 WriteFile(FileHandle handle, s64 offset, const void* pBuffer, u64 size, const WriteOption& option) {
    constexpr u32 kResultNoBuffer = 0x2F5E02, kResultBadOffset = 0x2F5A02, kResultNotForWriting = 0x307602;
    OpenedFile& file = s_Files.Get(handle.value);
    if (IsLogging()) host::Log("fs: WriteFile(%s): %llu bytes at %lld", file.path, static_cast<unsigned long long>(size), static_cast<long long>(offset));
    if (size != 0) {
        if (!IsBuffer(pBuffer, size)) return kResultNoBuffer;
        if (offset < 0) return kResultBadOffset;
        if (!file.isForWriting) return kResultNotForWriting;
        if (const host::Error error = file.Stage(~u64{0}); error != host::Error::None) return ToResult(error, file.path, *file.pJournal);
        const detail::SaveWork work;
        const s64 count = file.file.WriteAt(std::span(static_cast<const std::byte*>(pBuffer), size), static_cast<u64>(offset));
        const host::Error error = count < 0 ? static_cast<host::Error>(count) : host::Error::None;
        file.pJournal->NoteWrite(file.rest, static_cast<u64>(offset), size, error);
        if (error != host::Error::None) return ToResult(error, file.path, *file.pJournal);
    }
    return (option.flags & WriteOptionFlag_Flush) != 0 ? FlushFile(handle) : 0;
}
u32 FlushFile(FileHandle handle) {
    OpenedFile& file = s_Files.Get(handle.value);
    if (!file.isStaged) return 0;
    const host::Error error = [&] {
        const detail::SaveWork work;
        return file.file.Flush();
    }();
    if (error != host::Error::None) file.pJournal->NoteFailedFlush(file.rest);
    return ToResult(error, file.path, *file.pJournal);
}
u32 GetFileSize(s64* pOutSize, FileHandle handle) {
    OpenedFile& file = s_Files.Get(handle.value);
    s64 size = file.file.GetSize();
    if (size < 0 && file.pJournal) {
        ReadSave(file.path, [&] {
            size = file.file.GetSize();
            return size < 0 ? static_cast<host::Error>(size) : host::Error::None;
        });
    }
    *pOutSize = size > 0 ? size : 0;
    return 0;
}
u32 SetFileSize(FileHandle handle, s64 size) {
    OpenedFile& file = s_Files.Get(handle.value);
    if (IsLogging()) host::Log("fs: SetFileSize(%s): %lld bytes", file.path, static_cast<long long>(size));
    if (size < 0 || !file.isForWriting) return kResultOutOfRange;
    if (const host::Error error = file.Stage(static_cast<u64>(size)); error != host::Error::None) return ToResult(error, file.path, *file.pJournal);
    const host::Error error = file.file.Resize(static_cast<u64>(size));
    file.pJournal->NoteResize(file.rest, static_cast<u64>(size), error);
    return ToResult(error, file.path, *file.pJournal);
}

u32 CreateFile(const char* pPath, s64 size) {
    const GuestPath path(pPath);
    Resolved resolved;
    if (IsLogging()) host::Log("fs: CreateFile(%s): %lld bytes", path.GetText(), static_cast<long long>(size));
    if (size < 0) return kResultOutOfRange;
    if (!Resolve(path, &resolved) || !resolved.pJournal) return kResultPathNotFound;
    return ToResult(resolved.pJournal->CreateFile(resolved.rest, static_cast<u64>(size)), path.GetText(), *resolved.pJournal);
}
u32 DeleteFile(const char* pPath) {
    const GuestPath path(pPath);
    Resolved resolved;
    if (!Resolve(path, &resolved) || !resolved.pJournal) return kResultPathNotFound;
    return ToResult(resolved.pJournal->DeleteFile(resolved.rest), path.GetText(), *resolved.pJournal);
}
u32 RenameFile(const char* pPath, const char* pNewPath) {
    const GuestPath path(pPath), newPath(pNewPath);
    Resolved from, to;
    if (!Resolve(path, &from) || !Resolve(newPath, &to) || !from.pJournal || from.pJournal != to.pJournal) return kResultPathNotFound;
    return ToResult(from.pJournal->RenameFile(from.rest, to.rest), path.GetText(), *from.pJournal);
}

}  // namespace nn::fs
