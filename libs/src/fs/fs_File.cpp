#include "nn/fs/fs_File.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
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
void nvn_pool_file_read(uint64_t address, uint64_t size, int isDone);             // (nvn_native.c)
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
    const s64 count = file.file.ReadAt(std::span(static_cast<std::byte*>(pBuffer), size), static_cast<u64>(offset));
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
    if (isForWriting && !resolved.isWritable) return kResultPathNotFound;
    if (!isForWriting && FindInOverlay(path, &resolved.path)) host::Log("fs: OpenFile(%s): from the overlay", path.GetText());
    host::Result<host::File> file = host::File::Open(resolved.path.text, isForWriting ? host::OpenMode::Read | host::OpenMode::Write : host::OpenMode::Read);
    if (IsLogging()) host::Log("fs: OpenFile(%s)%s", path.GetText(), file ? "" : ": not found");
    if (!file) return isForWriting ? ToResult(file.GetError(), resolved.path) : kResultPathNotFound;
    OpenedFile* pFile = new OpenedFile{std::move(*file), {}};
    std::snprintf(pFile->path, sizeof(pFile->path), "%s", path.GetText());
    pOutHandle->value = s_Files.Add(pFile);
    return 0;
}
void CloseFile(FileHandle handle) { s_Files.Delete(handle.value); }

u32 ReadFile(FileHandle handle, s64 offset, void* pBuffer, u64 size) { return ReadAt(handle, offset, pBuffer, size) == size ? 0 : kResultOutOfRange; }
u32 ReadFile(u64* pOutRead, FileHandle handle, s64 offset, void* pBuffer, u64 size) {
    *pOutRead = ReadAt(handle, offset, pBuffer, size);
    return 0;
}
u32 ReadFile(u64* pOutRead, FileHandle handle, s64 offset, void* pBuffer, u64 size, const ReadOption&) {
    return ReadFile(pOutRead, handle, offset, pBuffer, size);
}

u32 WriteFile(FileHandle handle, s64 offset, const void* pBuffer, u64 size, const WriteOption&) {
    OpenedFile& file = s_Files.Get(handle.value);
    if (IsLogging()) host::Log("fs: WriteFile(%s): %llu bytes at %lld", file.path, static_cast<unsigned long long>(size), static_cast<long long>(offset));
    if (offset < 0 || !IsBuffer(pBuffer, size)) return kResultOutOfRange;
    const s64 count = file.file.WriteAt(std::span(static_cast<const std::byte*>(pBuffer), size), static_cast<u64>(offset));
    if (count >= 0 && static_cast<u64>(count) == size) return 0;
    host::Log("fs: %s: %llu bytes could not be written", file.path, static_cast<unsigned long long>(size));
    return kResultOutOfRange;
}
u32 FlushFile(FileHandle handle) {
    s_Files.Get(handle.value).file.Flush();
    return 0;
}
u32 GetFileSize(s64* pOutSize, FileHandle handle) {
    const s64 size = s_Files.Get(handle.value).file.GetSize();
    *pOutSize = size > 0 ? size : 0;
    return 0;
}
u32 SetFileSize(FileHandle handle, s64 size) {
    OpenedFile& file = s_Files.Get(handle.value);
    if (IsLogging()) host::Log("fs: SetFileSize(%s): %lld bytes", file.path, static_cast<long long>(size));
    if (size < 0) return kResultOutOfRange;
    return file.file.Resize(static_cast<u64>(size)) == host::Error::None ? 0 : kResultOutOfRange;
}

u32 CreateFile(const char* pPath, s64 size) {
    Resolved resolved;
    if (IsLogging()) host::Log("fs: CreateFile(%s): %lld bytes", GuestPath(pPath).GetText(), static_cast<long long>(size));
    if (size < 0) return kResultOutOfRange;
    if (!ResolveWritable(GuestPath(pPath), &resolved)) return kResultPathNotFound;
    MakeParents(resolved.path.text);
    host::Result<host::File> file = host::File::Open(resolved.path.text, host::OpenMode::Write | host::OpenMode::Create | host::OpenMode::Exclusive);
    if (!file) return ToResult(file.GetError(), resolved.path);
    return file->Resize(static_cast<u64>(size)) == host::Error::None ? 0 : kResultOutOfRange;
}
u32 DeleteFile(const char* pPath) {
    Resolved resolved;
    return ResolveWritable(GuestPath(pPath), &resolved) ? ToResult(host::RemoveFile(resolved.path.text), resolved.path) : kResultPathNotFound;
}
u32 RenameFile(const char* pPath, const char* pNewPath) {
    Resolved from, to;
    if (!ResolveWritable(GuestPath(pPath), &from) || !ResolveWritable(GuestPath(pNewPath), &to)) return kResultPathNotFound;
    return ToResult(host::Rename(from.path.text, to.path.text, host::Replace::No), from.path);
}

}  // namespace nn::fs
