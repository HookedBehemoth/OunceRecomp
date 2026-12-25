#include "nn/fs/fs_Directory.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <strings.h>
#include <utility>
#include <vector>

#include "fs_HandleTable.h"
#include "fs_Paths.h"
#include "host/host_File.h"

extern "C" {
/// (mods.c) Whether a mod has the file of the RomFS; the second calls add for each entry that mods have in a folder of the RomFS and `pFolder`, a path on the PC, has not
int hos_mods_romfs(const char* pPath, char* pOut, size_t capacity);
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
        const auto add = [](void* pSelf, const char* pName, int isFolder, uint64_t size) {
            Listing& self = *static_cast<Listing*>(pSelf);
            // (the game's own in other letters is the same one)
            const auto isSame = [&](const DirectoryEntry& entry) { return strcasecmp(entry.name, pName) == 0; };
            if (std::ranges::none_of(self.entries, isSame)) self.Add(pName, isFolder != 0, size);
        };
        return hos_mods_dir_extras(pPath, pFolder, add, this) != 0;
    }
    /// A folder of the RomFS, a mod's file in place of the game's
    bool AddRom(const GuestPath& path, const Resolved& resolved) {
        host::Result<host::Folder> folder = host::Folder::Open(resolved.path.text);
        for (host::FolderEntry entry; folder && folder->Next(&entry);) {
            const bool isFolder = entry.kind.type == host::PathKind::Type::Folder;
            HostPath name, mod;
            if (!isFolder && name.Set(path.GetRest(), entry.name) && hos_mods_romfs(name.text + std::strspn(name.text, "/"), mod.text, sizeof(mod.text)) != 0) {
                if (host::Result<host::File> file = host::File::Open(mod.text, host::OpenMode::Read)) entry.size = static_cast<u64>(std::max<int64_t>(file->GetSize(), 0));
            }
            Add(entry.name, isFolder, entry.size);
        }
        return AddMods(path.GetRest(), resolved.path.text) || folder;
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

}  // namespace

u32 GetEntryType(DirectoryEntryType* pOutType, const char* pPath) {
    using Type = host::PathKind::Type;
    const GuestPath path(pPath);
    Resolved resolved;
    if (!Resolve(path, &resolved)) return kResultPathNotFound;
    Type type = Type::None;
    if (resolved.pJournal) {
        ReadSave(path.GetText(), [&] {
            std::string place;
            host::Error error;
            type = resolved.pJournal->Find(resolved.rest, &place, &error);
            return type == Type::None ? error : host::Error::None;
        });
    } else {
        type = host::GetPathKind(resolved.path.text).type;
        if (type == Type::None && IsModFolder(path, resolved)) type = Type::Folder;
    }
    if (IsLogging()) host::Log("fs: GetEntryType(%s): %s", path.GetText(), type == Type::None ? "not found" : type == Type::Folder ? "directory" : "file");
    if (type == Type::None) return kResultPathNotFound;
    *pOutType = type == Type::Folder ? DirectoryEntryType_Directory : DirectoryEntryType_File;
    return 0;
}

u32 OpenDirectory(DirectoryHandle* pOutHandle, const char* pPath, int mode) {
    const GuestPath path(pPath);
    Resolved resolved;
    if (!Resolve(path, &resolved)) return kResultPathNotFound;
    Listing listing(mode);
    bool isFound;
    if (resolved.pJournal) {
        isFound = ReadSave(path.GetText(), [&] {
            listing.entries.clear();
            return resolved.pJournal->List(resolved.rest, [&](const char* pName, bool isFolder, u64 size) { listing.Add(pName, isFolder, size); });
        }) == host::Error::None;
    } else {
        isFound = listing.AddRom(path, resolved);
    }
    if (IsLogging()) host::Log("fs: OpenDirectory(%s, mode %d)%s, %d entries", path.GetText(), mode, isFound ? "" : ": not found", static_cast<int>(listing.entries.size()));
    if (!isFound) return kResultPathNotFound;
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
    const GuestPath path(pPath);
    Resolved resolved;
    if (!Resolve(path, &resolved) || !resolved.pJournal) return kResultPathNotFound;
    return ToResult(resolved.pJournal->MakeFolder(resolved.rest), path.GetText(), *resolved.pJournal);
}
u32 DeleteDirectoryRecursively(const char* pPath) {
    const GuestPath path(pPath);
    Resolved resolved;
    if (!Resolve(path, &resolved) || !resolved.pJournal) return kResultPathNotFound;
    return ToResult(resolved.pJournal->DeleteFolder(resolved.rest), path.GetText(), *resolved.pJournal);
}

}  // namespace nn::fs
