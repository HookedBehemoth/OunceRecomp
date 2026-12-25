#include "nn/fs/fs_Mount.h"

#include <atomic>
#include <cstdio>
#include <cstring>

#include "fs_Paths.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "host/host_Settings.h"
#include "ounce/ounce_SettingKeys.h"

extern "C" {
const char *hos_romfs_dir, *hos_user_dir;   // (hos_main.c sets them)
extern const uint64_t hos_program_id;       // (the image's)
int hos_mods_romfs(const char* pPath, char* pOut, size_t capacity);   // (mods.c: whether a mod has the file)
}

namespace nn::fs {

namespace {

using detail::HostPath;

class MountTable {
public:
    /// The name's folder is replaced when it is mounted already. False: the table is full
    bool Add(const char* pName, const char* pFolder, bool isWritable) {
        const host::ScopedWriteLock lock(m_Lock);
        Mount* pMount = Find([&](const Mount& mount) { return std::strcmp(mount.name, pName) == 0; });
        if (!pMount) {
            if (m_Count == kCapacity) return false;
            pMount = &m_Mounts[m_Count++];
        }
        std::snprintf(pMount->name, sizeof(pMount->name), "%s", pName);
        std::snprintf(pMount->folder.text, sizeof(pMount->folder.text), "%s", pFolder);
        pMount->isWritable = isWritable;
        return true;
    }
    void Remove(const char* pName) {
        const host::ScopedWriteLock lock(m_Lock);
        if (Mount* pMount = Find([&](const Mount& mount) { return std::strcmp(mount.name, pName) == 0; })) *pMount = m_Mounts[--m_Count];
    }
    bool Resolve(const detail::GuestPath& path, detail::Resolved* pOut) {
        const host::ScopedReadLock lock(m_Lock);
        const Mount* pMount = Find([&](const Mount& mount) { return path.HasMount(mount.name); });
        if (!pMount) return false;
        pOut->isWritable = pMount->isWritable;
        pOut->isRom = !pMount->isWritable;
        if (pOut->isRom && hos_mods_romfs(path.GetRest(), pOut->path.text, sizeof(pOut->path.text)) != 0) return true;
        return pOut->path.Set(pMount->folder.text, path.GetRest());
    }

private:
    static constexpr int kCapacity = 16;

    struct Mount {
        char name[32];
        HostPath folder;
        bool isWritable;
    };
    template <typename F>
    Mount* Find(F&& isWanted) {
        for (int i = 0; i < m_Count; ++i) {
            if (isWanted(m_Mounts[i])) return &m_Mounts[i];
        }
        return nullptr;
    }

    host::ReaderWriterLock m_Lock;
    Mount m_Mounts[kCapacity]{};
    int m_Count = 0;
};
constinit MountTable s_Mounts;

u32 Mount(const char* pName, const char* pFolder, bool isWritable) {
    const char* pMountName = pName ? pName : "";
    if (!s_Mounts.Add(pMountName, pFolder, isWritable)) {
        host::Log("fs: %s: not mounted (too many mounts already)", pMountName);
        return detail::kResultNotMounted;
    }
    host::Log("fs: mounted %s: -> %s", pMountName, pFolder);
    return 0;
}

/// Whether something can be made in the folder: a folder is, and removed again
bool IsWritable(const HostPath& folder) {
    HostPath probe;
    if (!probe.Set(folder.text, ".write_test")) return false;
    const host::Error error = host::MakeFolder(probe.text);
    if (error != host::Error::None && error != host::Error::Exists) return false;
    return host::RemoveFolder(probe.text) == host::Error::None;
}

/// Refused changes: a path is said once in a row, as the game tries a save again without a pause
constinit std::atomic<u64> s_LastRefused{0};
bool IsNewRefusal(const char* pPath) {
    u64 hash = 0xCBF29CE484222325;
    for (; *pPath != 0; ++pPath) hash = (hash ^ static_cast<u8>(*pPath)) * 0x100000001B3;
    return s_LastRefused.exchange(hash, std::memory_order_relaxed) != hash;
}

u32 MountUserFolder(const char* pName, const char* pSubfolder) {
    HostPath folder;
    if (!folder.Set(hos_user_dir, pSubfolder)) return detail::kResultNotMounted;
    detail::MakeParents(folder.text);
    host::MakeFolder(folder.text);
    if (host::GetPathKind(folder.text).type != host::PathKind::Type::Folder) {
        host::Log("fs: %s cannot be made: nothing of %s: is kept", folder.text, pName);
        return detail::kResultNotMounted;
    }
    // (the game would wait for its first save for ever)
    if (!IsWritable(folder)) host::Fatal("fs: the folder %s cannot be written: the game does not run without it", folder.text);
    return Mount(pName, folder.text, true);
}

using Hex = unsigned long long;

}  // namespace

bool HostPath::Set(const char* pFolder, const char* pRest) {
    return std::snprintf(text, sizeof(text), "%s/%s", pFolder, pRest) < static_cast<int>(sizeof(text));
}

detail::GuestPath::GuestPath(const char* pPath) {
    const size_t length = pPath ? strnlen(pPath, sizeof(m_Text)) : 0;
    std::snprintf(m_Text, sizeof(m_Text), "%s", length != 0 && length < sizeof(m_Text) ? pPath : "");
    const char* pColon = std::strchr(m_Text, ':');
    if (!pColon) return;
    m_MountLength = static_cast<size_t>(pColon - m_Text);
    const char* pRest = pColon + 1;
    pRest += std::strspn(pRest, "/");
    for (const char* pPart = pRest; *pPart != 0; pPart += std::strspn(pPart, "/")) {
        const size_t partLength = std::strcspn(pPart, "/");
        if ((partLength == 1 && pPart[0] == '.') || (partLength == 2 && pPart[0] == '.' && pPart[1] == '.')) return;
        for (size_t i = 0; i < partLength; ++i) {
            if (static_cast<unsigned char>(pPart[i]) < 0x20) return;
        }
        pPart += partLength;
    }
    m_pRest = pRest;
}
bool detail::GuestPath::HasMount(const char* pName) const {
    return std::strlen(pName) == m_MountLength && std::strncmp(pName, m_Text, m_MountLength) == 0;
}

bool detail::Resolve(const GuestPath& path, Resolved* pOut) { return path.IsValid() && s_Mounts.Resolve(path, pOut); }
bool detail::ResolveWritable(const GuestPath& path, Resolved* pOut) { return Resolve(path, pOut) && pOut->isWritable; }

void detail::MakeParents(const char* pPath) {
    HostPath parent;
    std::snprintf(parent.text, sizeof(parent.text), "%s", pPath);
    if (parent.text[0] == 0) return;
    for (char* pAt = parent.text + 1; (pAt = std::strchr(pAt, '/')) != nullptr; *pAt++ = '/') {
        *pAt = 0;
        host::MakeFolder(parent.text);
    }
}

u32 detail::ToResult(host::Error error, const HostPath& path) {
    switch (error) {
    case host::Error::None: return 0;
    case host::Error::Exists: return kResultPathAlreadyExists;
    case host::Error::NotFound: return kResultPathNotFound;
    default: break;
    }
    if (IsNewRefusal(path.text)) {
        host::Log("fs: %s cannot be changed (%s)", path.text, error == host::Error::Access ? "not allowed" : "the PC's file system refused it");
    }
    return kResultPathNotFound;
}

bool detail::IsLogging() { return host::GetSettings().Get(ounce::setting::LOG_FS); }

u32 QueryMountRomCacheSize(u64* pOutSize) {
    *pOutSize = 0x10000;
    return 0;
}
u32 MountRom(const char* pName) {
    if (!hos_romfs_dir) host::Fatal("fs: MountRom but no RomFS folder given (--romfs)");
    return Mount(pName, hos_romfs_dir, false);
}
u32 MountRom(const char* pName, void*, u64) { return MountRom(pName); }

u32 MountSaveData(const char* pName, const account::Uid& uid) {
    char folder[64];
    std::snprintf(folder, sizeof(folder), "save/%016llx/%016llx%016llx", static_cast<Hex>(hos_program_id), static_cast<Hex>(uid.high), static_cast<Hex>(uid.low));
    return MountUserFolder(pName, folder);
}
u32 MountTemporaryStorage(const char* pName) {
    char folder[32];
    std::snprintf(folder, sizeof(folder), "temp/%016llx", static_cast<Hex>(hos_program_id));
    return MountUserFolder(pName, folder);
}
void Unmount(const char* pName) { s_Mounts.Remove(pName ? pName : ""); }

}  // namespace nn::fs
