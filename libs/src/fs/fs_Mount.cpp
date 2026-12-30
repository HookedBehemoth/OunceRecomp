#include "nn/fs/fs_Mount.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <vector>

#include "fs_Paths.h"
#include "host/host_File.h"
#include "host/host_Log.h"
#include "host/host_Mutex.h"
#include "host/host_Notice.h"
#include "host/host_Process.h"
#include "host/host_Settings.h"
#include "nn/fs/fs_HostFiles.h"
#include "ounce/ounce_SettingKeys.h"

extern "C" const uint64_t hos_program_id;   // (the image's)

namespace nn::fs {

namespace {

using detail::HostPath;
using detail::SaveJournal;

constinit HostFiles s_HostFiles;

/// The path's own entry outlasts a power cut
host::Error FlushParent(const char* pPath) {
    HostPath parent;
    std::snprintf(parent.text, sizeof(parent.text), "%s", pPath);
    char* pSlash = std::strrchr(parent.text, '/');
    if (!pSlash || pSlash == parent.text) return host::Error::None;
    *pSlash = 0;
    const host::Error error = host::FlushFolder(parent.text);
    return error == host::Error::Access ? host::Error::None : error;   // (one that cannot be read: nothing of ours is new in it)
}
/// Every folder above the path
host::Error MakeParents(const char* pPath) {
    HostPath parent;
    std::snprintf(parent.text, sizeof(parent.text), "%s", pPath);
    if (parent.text[0] == 0) return host::Error::Invalid;
    for (char* pAt = parent.text + 1; (pAt = std::strchr(pAt, '/')) != nullptr; *pAt++ = '/') {
        *pAt = 0;
        const host::Error error = host::MakeFolder(parent.text);
        if (error == host::Error::None) {
            if (const host::Error flushed = FlushParent(parent.text); flushed != host::Error::None) return flushed;
        }
        // (one above that cannot be made or read may be there all the same)
        else if (error != host::Error::Exists && !host::GetPathKind(parent.text)) return error;
    }
    return host::Error::None;
}

class MountTable {
public:
    /// The name's folder is replaced when it is mounted already. False: the table is full
    bool Add(const char* pName, const char* pFolder, std::shared_ptr<SaveJournal> pJournal) {
        const host::ScopedWriteLock lock(m_Lock);
        Mount* pMount = Find([&](const Mount& mount) { return std::strcmp(mount.name, pName) == 0; });
        if (!pMount) {
            if (m_Count == kCapacity) return false;
            pMount = &m_Mounts[m_Count++];
        }
        std::snprintf(pMount->name, sizeof(pMount->name), "%s", pName);
        std::snprintf(pMount->folder.text, sizeof(pMount->folder.text), "%s", pFolder);
        pMount->pJournal = std::move(pJournal);
        return true;
    }
    void Remove(const char* pName) {
        const host::ScopedWriteLock lock(m_Lock);
        Mount* pMount = Find([&](const Mount& mount) { return std::strcmp(mount.name, pName) == 0; });
        if (!pMount) return;
        *pMount = m_Mounts[--m_Count];
        m_Mounts[m_Count].pJournal = nullptr;
    }
    bool Resolve(const detail::GuestPath& path, detail::Resolved* pOut) {
        const host::ScopedReadLock lock(m_Lock);
        const Mount* pMount = Find([&](const Mount& mount) { return path.HasMount(mount.name); });
        if (!pMount) return false;
        pOut->pJournal = pMount->pJournal;
        pOut->isRom = !pMount->pJournal;
        if (pOut->pJournal) {
            for (const char* pPart = path.GetRest(); *pPart != 0; pPart += std::strspn(pPart, "/")) {
                const size_t length = std::strcspn(pPart, "/");
                pOut->rest.append(pOut->rest.empty() ? "" : "/").append(pPart, length);
                pPart += length;
            }
            return true;
        }
        if (s_HostFiles.findModFile && s_HostFiles.findModFile(path.GetRest(), pOut->path.text, sizeof(pOut->path.text))) return true;
        return pOut->path.Set(pMount->folder.text, path.GetRest());
    }
    /// Null: no such mount, or a read-only one
    std::shared_ptr<SaveJournal> GetJournal(const char* pName, bool* pIsMounted) {
        const host::ScopedReadLock lock(m_Lock);
        const Mount* pMount = Find([&](const Mount& mount) { return std::strcmp(mount.name, pName) == 0; });
        *pIsMounted = pMount != nullptr;
        return pMount ? pMount->pJournal : nullptr;
    }
    /// When a save last changed that is not committed; 0: there is none
    s64 GetChangedNs() {
        const host::ScopedReadLock lock(m_Lock);
        s64 last = 0;
        for (int i = 0; i < m_Count; ++i) {
            if (m_Mounts[i].pJournal) last = std::max(last, m_Mounts[i].pJournal->GetChangedNs());
        }
        return last;
    }

private:
    static constexpr int kCapacity = 16;

    struct Mount {
        char name[32];
        HostPath folder;
        std::shared_ptr<SaveJournal> pJournal;   ///< null: read-only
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
MountTable& GetMounts() {
    static MountTable& s_Mounts = *new MountTable;   // (the process ends without destructors)
    return s_Mounts;
}

u32 Mount(const char* pName, const char* pFolder, std::shared_ptr<SaveJournal> pJournal) {
    const char* pMountName = pName ? pName : "";
    if (!GetMounts().Add(pMountName, pFolder, std::move(pJournal))) {
        host::Log("fs: %s: not mounted (too many mounts already)", pMountName);
        return detail::kResultNotMounted;
    }
    host::Log("fs: mounted %s: -> %s", pMountName, pFolder);
    return 0;
}

/// Whether something can be made in the folder: Access, NoSpace, or what else is wrong
host::Error TryFolder(const char* pFolder) {
    constexpr int kTries = 5;
    constexpr s64 kPauseNs = 100000000;   // (Windows: a virus scanner holds a new folder for a moment)
    char name[48];
    std::snprintf(name, sizeof(name), ".write_test.%u", host::GetProcessId());
    HostPath probe;
    if (!probe.Set(pFolder, name)) return host::Error::Invalid;
    // (those of processes that were killed here; only empty folders go)
    if (host::Result<host::Folder> folder = host::Folder::Open(pFolder)) {
        HostPath left;
        for (host::FolderEntry entry; folder->Next(&entry);) {
            if (std::strncmp(entry.name, name, std::strlen(".write_test.")) == 0 && left.Set(pFolder, entry.name)) host::RemoveFolder(left.text);
        }
    }
    host::Error error;
    for (int i = 0; i < kTries; ++i) {
        if (i != 0) host::SleepNs(kPauseNs);
        error = host::MakeFolder(probe.text);
        host::RemoveFolder(probe.text);
        if (error == host::Error::None || error == host::Error::Exists) return host::Error::None;
    }
    return error;
}

constinit std::atomic<bool> s_IsEnding{false};
constinit std::atomic<u32> s_Refusals{0};   ///< all of them

/// The process ends while a save is under way: until its commit, or until the PC refuses it (again)
void WaitForSave() {
    constexpr s64 kMostWorkNs = 60000000000, kMostNs = 5000000000, kQuietNs = 1000000000, kPauseNs = 5000000;
    const s64 start = host::NowNs();
    s_IsEnding.store(true, std::memory_order_release);
    const u32 refusals = s_Refusals.load(std::memory_order_acquire);
    const char* pWhy;
    s64 quietSince = start;   // (what the game does next has a second, from its last change or the end of our work for it)
    for (;; host::SleepNs(kPauseNs)) {
        const bool isWorking = detail::SaveWork::IsGoingOn();
        const s64 changed = GetMounts().GetChangedNs(), now = host::NowNs();
        if (changed == 0 && !isWorking) return;
        quietSince = isWorking ? now : std::max(quietSince, changed);
        if (s_Refusals.load(std::memory_order_acquire) != refusals) pWhy = "the PC refuses them";
        else if (isWorking && now - start >= kMostWorkNs) pWhy = "the disk has not taken them for a minute";
        else if (!isWorking && now - start >= kMostNs) pWhy = "the game still writes after 5 s";
        else if (!isWorking && now - quietSince >= kQuietNs) pWhy = "the game has done nothing for a second";
        else continue;
        host::Log("fs: the last changes of a save are not committed (%s): the program ends without them", pWhy);
        return;
    }
}

/// A second, less when the process ends
void PauseAfterRefusal() {
    constexpr int kSteps = 100;
    constexpr s64 kStepNs = 10000000;
    for (int i = 0; i < kSteps && !s_IsEnding.load(std::memory_order_acquire); ++i) host::SleepNs(kStepNs);
}

constexpr char kSavingFailed[] = "Saving failed";

/// The player learns of a full disk at once, and of anything else when it lasts
void TellPlayer(host::Error error, SaveJournal& journal) {
    if (const int count = journal.CountRefusal(); !journal.IsPlayers() || (count < 2 && error != host::Error::NoSpace)) return;
    char text[1200];
    std::snprintf(text, sizeof(text), "%s: %s (%s).%s", kSavingFailed, host::GetErrorText(error), journal.GetFolder().c_str(), journal.HasWholeSave() ? " Your last save is kept." : "");
    host::SetNotice(text);
}

/// Refused changes: a path is said once in a row, as the game tries a save again without a pause
constinit std::atomic<u64> s_LastRefused{0};
bool IsNewRefusal(const char* pPath) {
    u64 hash = 0xCBF29CE484222325;
    for (; *pPath != 0; ++pPath) hash = (hash ^ static_cast<u8>(*pPath)) * 0x100000001B3;
    return s_LastRefused.exchange(hash, std::memory_order_relaxed) != hash;
}

u32 MountUserFolder(const char* pName, const char* pSubfolder, bool isPlayers) {
    HostPath folder, real;
    const char* pUser = s_HostFiles.pUserFolder;
    if (!folder.Set(pUser, pSubfolder)) host::Fatal("fs: the path of the save folder is too long: %s/%s", pUser, pSubfolder);
    // What will not change ends the program, as the game would wait for its first save for ever. Anything else is tried again
    const auto check = [&](host::Error error, const char* pWhat) {
        if (error == host::Error::Access) host::Fatal("fs: the save folder %s cannot be %s: %s", folder.text, pWhat, host::GetErrorText(error));
        if (error != host::Error::None) host::Log("fs: the save folder %s cannot be %s: %s", folder.text, pWhat, host::GetErrorText(error));
        return error;
    };
    GetMounts().Remove(pName ? pName : "");   // (its lock goes first)
    std::shared_ptr<SaveJournal> pJournal;
    detail::ReadSave(folder.text, [&] {
        host::Error error = MakeParents(folder.text);
        if (error == host::Error::None) error = host::MakeFolder(folder.text);
        if (error == host::Error::Exists && host::GetPathKind(folder.text, &error).type == host::PathKind::Type::File) error = host::Error::Access;
        // (its own entry is flushed with the staging folder's, which is beside it)
        if (check(error, "made") != host::Error::None) return error;
        error = TryFolder(folder.text);
        if (check(error, "written") != host::Error::None && error != host::Error::NoSpace) return error;
        // (the staging folder is beside the folder itself, on its disk: not beside a link to it)
        if (check(error = host::GetRealPath(folder.text, real.text, sizeof(real.text)), "found") != host::Error::None) return error;
        // (where that is not possible, a disk's own top folder: beside the link. An unfinished save may be at either)
        std::vector<std::shared_ptr<SaveJournal>> places{std::make_shared<SaveJournal>(real.text, real.text + std::string(".staging"), isPlayers)};
        if (std::strcmp(real.text, folder.text) != 0) places.push_back(std::make_shared<SaveJournal>(real.text, folder.text + std::string(".staging"), isPlayers));
        for (const std::shared_ptr<SaveJournal>& pPlace : places) {
            if ((error = pPlace->Recover()) == host::Error::None) continue;
            host::Log("fs: %s", pPlace->GetProblem().c_str());
            return error;
        }
        for (const std::shared_ptr<SaveJournal>& pPlace : places) {
            pJournal = pPlace;
            if ((error = pPlace->Open()) == host::Error::None) return error;
            host::Log("fs: %s", pPlace->GetProblem().c_str());
            if (error != host::Error::Access) return error == host::Error::NoSpace ? host::Error::None : error;   // (the game starts, and its saves fail until there is room)
        }
        host::Fatal("fs: %s", places[0]->GetProblem().c_str());
    }, true);
    host::SetBeforeExit(host::ExitStep::Files, WaitForSave);
    return Mount(pName, folder.text, std::move(pJournal));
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
            if (static_cast<unsigned char>(pPart[i]) < 0x20 || pPart[i] == '\\') return;   // ('\\' parts a path on Windows)
        }
        pPart += partLength;
    }
    m_pRest = pRest;
}
bool detail::GuestPath::HasMount(const char* pName) const {
    return std::strlen(pName) == m_MountLength && std::strncmp(pName, m_Text, m_MountLength) == 0;
}

bool detail::Resolve(const GuestPath& path, Resolved* pOut) { return path.IsValid() && GetMounts().Resolve(path, pOut); }

u32 detail::ToResult(host::Error error, const char* pPath, SaveJournal& journal) {
    switch (error) {
    case host::Error::None: return 0;
    case host::Error::Exists: return kResultPathAlreadyExists;
    case host::Error::NotFound: return kResultPathNotFound;
    case host::Error::NotEmpty: return kResultDirectoryNotEmpty;
    default: break;
    }
    if (IsNewRefusal(pPath)) host::Log("fs: %s cannot be changed: %s", pPath, host::GetErrorText(error));
    TellPlayer(error, journal);
    s_Refusals.fetch_add(1, std::memory_order_acq_rel);
    PauseAfterRefusal();
    return error == host::Error::NoSpace ? kResultNotEnoughSpace : kResultPathNotFound;
}

void SetHostFiles(const HostFiles& files) { s_HostFiles = files; }
const HostFiles& detail::GetHostFiles() { return s_HostFiles; }

bool detail::IsLogging() { return host::GetSettings().Get(ounce::setting::LOG_FS); }

u32 QueryMountRomCacheSize(u64* pOutSize) {
    *pOutSize = 0x10000;
    return 0;
}
u32 MountRom(const char* pName) {
    if (!s_HostFiles.pRomFolder) host::Fatal("fs: MountRom but no RomFS folder given (--romfs)");
    // (a developer's build has none beside it: `ounce run` gives the dump's; without one the game's first file is null)
    if (!host::GetPathKind(s_HostFiles.pRomFolder))
        host::Fatal("fs: the game's files are not at %s: start a developer's build with `ounce run`, or give --romfs <the dump's romfs folder>", s_HostFiles.pRomFolder);
    return Mount(pName, s_HostFiles.pRomFolder, nullptr);
}
u32 MountRom(const char* pName, void*, u64) { return MountRom(pName); }

u32 MountSaveData(const char* pName, const account::Uid& uid) {
    char folder[64];
    std::snprintf(folder, sizeof(folder), "save/%016llx/%016llx%016llx", static_cast<Hex>(hos_program_id), static_cast<Hex>(uid.high), static_cast<Hex>(uid.low));
    return MountUserFolder(pName, folder, true);
}
u32 MountTemporaryStorage(const char* pName) {
    char folder[32];
    std::snprintf(folder, sizeof(folder), "temp/%016llx", static_cast<Hex>(hos_program_id));
    return MountUserFolder(pName, folder, false);
}
void Unmount(const char* pName) { GetMounts().Remove(pName ? pName : ""); }

u32 Commit(const char* pName) {
    constexpr u32 kResultWriteModeFileNotClosed = 0x327202;
    const char* pMountName = pName ? pName : "";
    bool isMounted;
    const std::shared_ptr<SaveJournal> pJournal = GetMounts().GetJournal(pMountName, &isMounted);
    if (detail::IsLogging()) host::Log("fs: Commit(%s)%s", pMountName, !pJournal ? ": nothing to commit" : pJournal->GetChangedNs() == 0 ? ": no changes" : "");
    if (!isMounted) return detail::kResultNotMounted;
    if (!pJournal) return 0;
    bool hasOpenFiles;
    const host::Error error = [&] {
        const detail::SaveWork work;
        return pJournal->Commit(&hasOpenFiles);
    }();
    if (hasOpenFiles) return kResultWriteModeFileNotClosed;
    if (error == host::Error::None && pJournal->TakeRefusals() != 0 && pJournal->IsPlayers()) {
        // (not a later one, of a save that was set aside)
        host::ClearNotice(kSavingFailed);
        host::Log("fs: %s: saved again", pMountName);
    }
    return detail::ToResult(error, pMountName, *pJournal);
}

}  // namespace nn::fs
