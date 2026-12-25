#include "nn/fs/fs_Directory.h"

#include <algorithm>
#include <cstdio>
#include <utility>
#include <vector>

#include "fs_HandleTable.h"
#include "fs_Paths.h"
#include "host/host_File.h"

extern "C" {
/// (mods.c) Calls add for each entry that mods have in a folder of the RomFS and `pFolder`, a path on the PC, has not
int hos_mods_dir_extras(const char* pPath, const char* pFolder, void (*add)(void* pArgument, const char* pName, int isFolder, uint64_t size), void* pArgument);
}

namespace nn::fs {

namespace {

using namespace detail;

/// A folder's entries as they were when it was opened: its own, then the mods'
struct Listing {
    explicit Listing(int openMode) : mode(openMode) {}

    void Add(const char* pName, bool isFolder, u64 size) {
        if ((mode & (isFolder ? OpenDirectoryMode_Directory : OpenDirectoryMode_File)) == 0) return;
        DirectoryEntry& entry = entries.emplace_back();
        std::snprintf(entry.name, sizeof(entry.name), "%s", pName);
        entry.type = isFolder ? DirectoryEntryType_Directory : DirectoryEntryType_File;
        entry.fileSize = static_cast<s64>(size);
    }
    /// Whether mods have any
    bool AddMods(const char* pPath, const char* pFolder) {
        return hos_mods_dir_extras(
                   pPath, pFolder, [](void* pSelf, const char* pName, int isFolder, uint64_t size) { static_cast<Listing*>(pSelf)->Add(pName, isFolder != 0, size); },
                   this) != 0;
    }

    std::vector<DirectoryEntry> entries;
    size_t next = 0;
    int mode;
};
constinit HandleTable<Listing> s_Directories;

/// A folder of the RomFS that only mods have
bool IsModFolder(const GuestPath& path, const Resolved& resolved) {
    return resolved.isRom && Listing(0).AddMods(path.GetRest(), "<");   // (no such folder: every entry counts)
}

host::Error DeleteLink(const char* pPath) {
    const host::Error error = host::RemoveFile(pPath);
    return error == host::Error::None ? error : host::RemoveFolder(pPath);   // (Windows: a link to a folder is one)
}
/// Why the folder is still there: the first entry's reason that stayed
host::Error DeleteTree(const char* pFolder) {
    host::Error first = host::Error::None;
    if (host::Result<host::Folder> folder = host::Folder::Open(pFolder)) {
        for (host::FolderEntry entry; folder->Next(&entry);) {
            HostPath path;
            host::Error error = host::Error::Invalid;
            if (path.Set(pFolder, entry.name)) {
                error = entry.kind.isLink ? DeleteLink(path.text)
                        : entry.kind.type == host::PathKind::Type::Folder ? DeleteTree(path.text)
                                                                          : host::RemoveFile(path.text);
            }
            if (first == host::Error::None) first = error;
        }
    }
    const host::Error error = host::RemoveFolder(pFolder);
    return first != host::Error::None ? first : error;
}

}  // namespace

u32 GetEntryType(DirectoryEntryType* pOutType, const char* pPath) {
    const GuestPath path(pPath);
    Resolved resolved;
    if (!Resolve(path, &resolved)) return kResultPathNotFound;
    host::PathKind::Type type = host::GetPathKind(resolved.path.text).type;
    if (type == host::PathKind::Type::None && IsModFolder(path, resolved)) type = host::PathKind::Type::Folder;
    const bool isFolder = type == host::PathKind::Type::Folder;
    if (IsLogging()) host::Log("fs: GetEntryType(%s): %s", path.GetText(), type == host::PathKind::Type::None ? "not found" : isFolder ? "directory" : "file");
    if (type == host::PathKind::Type::None) return kResultPathNotFound;
    *pOutType = isFolder ? DirectoryEntryType_Directory : DirectoryEntryType_File;
    return 0;
}

u32 OpenDirectory(DirectoryHandle* pOutHandle, const char* pPath, int mode) {
    const GuestPath path(pPath);
    Resolved resolved;
    if (!Resolve(path, &resolved)) return kResultPathNotFound;
    Listing listing(mode);
    host::Result<host::Folder> folder = host::Folder::Open(resolved.path.text);
    if (folder) {
        for (host::FolderEntry entry; folder->Next(&entry);) listing.Add(entry.name, entry.kind.type == host::PathKind::Type::Folder, entry.size);
    }
    const size_t own = listing.entries.size();
    const bool hasMods = resolved.isRom && listing.AddMods(path.GetRest(), resolved.path.text);
    if (IsLogging()) {
        host::Log("fs: OpenDirectory(%s, mode %d)%s, %d entries from mods", path.GetText(), mode, folder ? "" : ": not found",
                  static_cast<int>(listing.entries.size() - own));
    }
    if (!folder && !hasMods) return kResultPathNotFound;
    pOutHandle->value = s_Directories.Add(new Listing(std::move(listing)));
    return 0;
}
void CloseDirectory(DirectoryHandle handle) { s_Directories.Delete(handle.value); }

u32 ReadDirectory(s64* pOutCount, DirectoryEntry* pEntries, DirectoryHandle handle, s64 capacity) {
    Listing& listing = s_Directories.Get(handle.value);
    const size_t count = std::min(listing.entries.size() - listing.next, static_cast<size_t>(std::max<s64>(capacity, 0)));
    std::copy_n(listing.entries.begin() + static_cast<std::ptrdiff_t>(listing.next), count, pEntries);
    listing.next += count;
    *pOutCount = static_cast<s64>(count);
    return 0;
}
u32 GetDirectoryEntryCount(s64* pOutCount, DirectoryHandle handle) {
    *pOutCount = static_cast<s64>(s_Directories.Get(handle.value).entries.size());
    return 0;
}

u32 CreateDirectory(const char* pPath) {
    Resolved resolved;
    if (!ResolveWritable(GuestPath(pPath), &resolved)) return kResultPathNotFound;
    MakeParents(resolved.path.text);
    return ToResult(host::MakeFolder(resolved.path.text), resolved.path);
}
u32 DeleteDirectoryRecursively(const char* pPath) {
    Resolved resolved;
    if (!ResolveWritable(GuestPath(pPath), &resolved)) return kResultPathNotFound;
    const bool isLink = host::GetPathKind(resolved.path.text).isLink;
    return ToResult(isLink ? DeleteLink(resolved.path.text) : DeleteTree(resolved.path.text), resolved.path);
}

}  // namespace nn::fs
