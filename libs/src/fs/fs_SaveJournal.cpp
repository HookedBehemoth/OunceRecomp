#include "fs_SaveJournal.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <set>
#include <span>
#include <utility>

#include "host/host_Clock.h"
#include "host/host_Log.h"

namespace nn::fs::detail {

namespace {

using host::Error;
using host::OpenMode;
using host::PathKind;
using host::Replace;
using Type = host::PathKind::Type;

constexpr char kHead[] = "ounce save commit 1\n";
constexpr int kMostSlots = 16;   // (processes at once on one save folder)

std::string GetParent(std::string_view path) {
    const size_t slash = path.rfind('/');
    return std::string(slash == path.npos ? std::string_view() : path.substr(0, slash));
}
bool IsBelow(std::string_view path, std::string_view folder) {
    return folder.empty() || (path.size() > folder.size() && path.starts_with(folder) && path[folder.size()] == '/');
}

/// The folders of `path` below `root`, those that are missing
Error MakeFolders(const std::string& root, std::string_view path) {
    for (size_t slash = 0; slash != path.npos && !path.empty();) {
        slash = path.find('/', slash != 0 ? slash + 1 : 0);
        const Error error = host::MakeFolder((root + "/" + std::string(path.substr(0, slash))).c_str());
        if (error != Error::None && error != Error::Exists) return error;
    }
    return Error::None;
}
Error MakeIfMissing(const std::string& path) {
    const Error error = host::MakeFolder(path.c_str());
    return error == Error::Exists ? Error::None : error;
}
Error IgnoreMissing(Error error) { return error == Error::NotFound ? Error::None : error; }

Error DeleteAny(const std::string& path) {
    const PathKind kind = host::GetPathKind(path.c_str());
    if (kind.type == Type::Folder && !kind.isLink) return DeleteTree(path.c_str());
    const Error error = host::RemoveFile(path.c_str());
    return error == Error::None || error == Error::NotFound ? Error::None : IgnoreMissing(host::RemoveFolder(path.c_str()));   // (Windows: a link to a folder is one)
}

Error ReadAll(const std::string& path, std::string* pOut) {
    host::Result<host::File> file = host::File::Open(path.c_str(), OpenMode::Read);
    if (!file) return file.GetError();
    const int64_t size = file->GetSize();
    if (size < 0) return static_cast<Error>(size);
    pOut->resize(static_cast<size_t>(size));
    const int64_t count = file->ReadAt(std::as_writable_bytes(std::span(*pOut)), 0);
    if (count < 0) return static_cast<Error>(count);
    return count == size ? Error::None : Error::Failed;
}
Error WriteAll(const std::string& path, std::string_view text) {
    host::Result<host::File> file = host::File::Open(path.c_str(), OpenMode::Write | OpenMode::Create | OpenMode::Truncate);
    if (!file) return file.GetError();
    const int64_t count = file->WriteAt(std::as_bytes(std::span(text)), 0);
    return count < 0 ? static_cast<Error>(count) : Error::None;
}
Error FlushFile(const std::string& path) {
    host::Result<host::File> file = host::File::Open(path.c_str(), OpenMode::Read | OpenMode::Write);
    return file ? file->Flush() : file.GetError();
}

/// Moves a staged file over the one in the save folder, which is a link to another disk at times: a copy there first then
Error MoveFile(const std::string& from, const std::string& to) {
    Error error = host::Rename(from.c_str(), to.c_str(), Replace::Yes);
    if (error != Error::Failed) return error;
    const std::string copy = to + ".new";
    std::string content;
    if ((error = ReadAll(from, &content)) != Error::None) return error;
    error = WriteAll(copy, content);
    if (error == Error::None) error = FlushFile(copy);
    if (error == Error::None) error = host::Rename(copy.c_str(), to.c_str(), Replace::Yes);
    if (error != Error::None) host::RemoveFile(copy.c_str());
    return error != Error::None ? error : host::RemoveFile(from.c_str());
}

std::string GetChecksum(std::string_view text) {
    u64 hash = 0xCBF29CE484222325;
    for (const char c : text) hash = (hash ^ static_cast<u8>(c)) * 0x100000001B3;
    char line[32];
    std::snprintf(line, sizeof(line), "end %016llx\n", static_cast<unsigned long long>(hash));
    return line;
}

/// One process at a time moves files into a save folder. Empty: not within 10 s
host::File LockMoves(const std::string& staging) {
    constexpr int kTries = 1000;
    constexpr s64 kPauseNs = 10000000;
    const std::string path = staging + "/moves.lock";
    for (int i = 0; i < kTries; ++i) {
        host::Result<host::File> file = host::File::Open(path.c_str(), OpenMode::Read | OpenMode::Write | OpenMode::Create);
        if (file && file->TryLock()) return std::move(*file);
        host::SleepNs(kPauseNs);
    }
    return {};
}

}  // namespace

s64 SaveJournal::GetNow() { return host::NowNs(); }

Error DeleteTree(const char* pFolder) {
    Error first = Error::None;
    if (host::Result<host::Folder> folder = host::Folder::Open(pFolder)) {
        for (host::FolderEntry entry; folder->Next(&entry);) {
            const Error error = DeleteAny(std::string(pFolder) + "/" + entry.name);
            if (first == Error::None) first = error;
        }
    }
    const Error error = host::RemoveFolder(pFolder);
    return first != Error::None ? first : error;
}

// ---- the marker ----

/// "remove <path>" for what goes first, "folder <path>" and "file <path>" for what comes, and the checksum of it all
Error SaveJournal::Write() {
    std::string text = kHead;
    for (const auto& [path, change] : m_Changes) {
        if (change.kind == Kind::Removed || change.isReplacing) text += "remove " + path + "\n";
    }
    for (const auto& [path, change] : m_Changes) {
        if (change.kind != Kind::Removed) text += (change.kind == Kind::Folder ? "folder " : "file ") + path + "\n";
    }
    text += GetChecksum(text);
    const std::string written = m_Slot + "/commit.new";
    Error error = WriteAll(written, text);
    if (error == Error::None) error = FlushFile(written);
    if (error == Error::None) error = host::Rename(written.c_str(), (m_Slot + "/commit").c_str(), Replace::Yes);
    if (error != Error::None) host::RemoveFile(written.c_str());
    return error;
}

bool SaveJournal::Parse(const std::string& text, Changes* pOut) {
    const size_t end = text.rfind("end ");
    if (!text.starts_with(kHead) || end == text.npos || std::string_view(text).substr(end) != GetChecksum(std::string_view(text).substr(0, end))) return false;
    for (size_t start = sizeof(kHead) - 1; start < end;) {
        const size_t lineEnd = text.find('\n', start);
        const std::string_view line = std::string_view(text).substr(start, lineEnd - start);
        const size_t space = line.find(' ');
        const std::string_view what = line.substr(0, space);
        const std::string path(line.substr(space + 1));
        if (what == "remove") pOut->insert({path, {Kind::Removed, true}});
        else pOut->insert_or_assign(path, Change{what == "folder" ? Kind::Folder : Kind::File, pOut->contains(path)});
        start = lineEnd + 1;
    }
    return true;
}

/// Each step may have been done before, in part or as a whole
Error SaveJournal::Apply(const std::string& folder, const std::string& slot, const Changes& changes, Step step) {
    std::set<std::string> touched;   // (the folders whose entries change)
    const auto flush = [&] {
        for (const std::string& path : touched) {
            if (const Error error = IgnoreMissing(host::FlushFolder((path.empty() ? folder : folder + "/" + path).c_str())); error != Error::None) return error;
        }
        touched.clear();
        return Error::None;
    };
    if (step == Step::Removals) {
        for (const auto& [path, change] : changes) {
            if (change.kind != Kind::Removed && !change.isReplacing) continue;
            if (const Error error = DeleteAny(folder + "/" + path); error != Error::None) return error;
            touched.insert(GetParent(path));
        }
        if (!touched.empty()) {
            if (const Error error = flush(); error != Error::None) return error;
            if (const Error error = host::Rename((slot + "/commit").c_str(), (slot + "/moves").c_str(), Replace::Yes); error != Error::None) return error;
            if (const Error error = host::FlushFolder(slot.c_str()); error != Error::None) return error;
        }
    }
    for (const auto& [path, change] : changes) {
        if (change.kind == Kind::Removed) continue;
        const std::string parent = change.kind == Kind::Folder ? path : GetParent(path);
        if (const Error error = MakeFolders(folder, parent); error != Error::None) return error;
        for (std::string above = parent;; above = GetParent(above)) {
            touched.insert(above);
            if (above.empty()) break;
        }
        if (change.kind == Kind::Folder) continue;
        const Error error = MoveFile(slot + "/files/" + path, folder + "/" + path);
        // (moved already, by the try before)
        if (error == Error::NotFound && host::GetPathKind((folder + "/" + path).c_str()).type == Type::File) continue;
        if (error != Error::None) return error;
    }
    if (const Error error = flush(); error != Error::None) return error;
    for (const char* pMarker : {"/commit", "/moves"}) {
        if (const Error error = IgnoreMissing(host::RemoveFile((slot + pMarker).c_str())); error != Error::None) return error;
    }
    return host::FlushFolder(slot.c_str());
}

/// What a process that ended has left there. Its lock and the moves' are held
Error SaveJournal::FinishSlot(const std::string& folder, const std::string& slot) {
    for (const Step step : {Step::Moves, Step::Removals}) {
        std::string text;
        const Error error = ReadAll(slot + (step == Step::Moves ? "/moves" : "/commit"), &text);
        if (error == Error::NotFound) continue;
        if (error != Error::None) return error;
        Changes changes;
        if (!Parse(text, &changes)) {   // (it has its name only once it was whole on the disk)
            host::Log("fs: the unfinished save in %s is damaged: kept there as damaged.*, and the older one is used", slot.c_str());
            for (const char* pKept : {"/damaged.files", "/damaged.commit"}) DeleteAny(slot + pKept);
            host::Rename((slot + "/files").c_str(), (slot + "/damaged.files").c_str(), Replace::Yes);
            return host::Rename((slot + (step == Step::Moves ? "/moves" : "/commit")).c_str(), (slot + "/damaged.commit").c_str(), Replace::Yes);
        }
        host::Log("fs: finishing a save of %d changes in %s", static_cast<int>(changes.size()), folder.c_str());
        if (const Error applied = Apply(folder, slot, changes, step); applied != Error::None) return applied;
    }
    host::RemoveFile((slot + "/commit.new").c_str());
    return DeleteAny(slot + "/files");
}

// ---- the staging folder ----

Error SaveJournal::OpenSlot() {
    if (!m_Slot.empty()) return Error::None;
    Error error = MakeIfMissing(m_Staging);
    for (int i = 1; i <= kMostSlots && error == Error::None; ++i) {
        const std::string slot = m_Staging + "/" + std::to_string(i);
        if ((error = MakeIfMissing(slot)) != Error::None) return error;
        host::Result<host::File> lock = host::File::Open((slot + "/lock").c_str(), OpenMode::Read | OpenMode::Write | OpenMode::Create);
        if (!lock) return lock.GetError();
        if (!lock->TryLock()) continue;   // (another process's)
        const host::File moves = LockMoves(m_Staging);
        if (!moves) return Error::TimedOut;
        if ((error = FinishSlot(m_Folder, slot)) != Error::None) return error;   // (the older save is not to be taken for the last)
        m_Lock = std::move(*lock);
        m_Slot = slot;
        return Error::None;
    }
    return error != Error::None ? error : Error::Failed;
}

/// The unfinished commits of processes that ended: this one's comes after them
Error SaveJournal::FinishOthers() {
    for (int i = 1; i <= kMostSlots; ++i) {
        const std::string slot = m_Staging + "/" + std::to_string(i);
        if (slot == m_Slot || (!host::GetPathKind((slot + "/commit").c_str()) && !host::GetPathKind((slot + "/moves").c_str()))) continue;
        host::Result<host::File> lock = host::File::Open((slot + "/lock").c_str(), OpenMode::Read | OpenMode::Write | OpenMode::Create);
        if (!lock || !lock->TryLock()) continue;
        if (const Error error = FinishSlot(m_Folder, slot); error != Error::None) return error;
    }
    return Error::None;
}

Error SaveJournal::Open() {
    const host::ScopedLock lock(m_Mutex);
    if (const Error error = OpenSlot(); error != Error::None) return error;
    const host::File moves = LockMoves(m_Staging);
    return moves ? FinishOthers() : Error::TimedOut;
}

SaveJournal::~SaveJournal() {
    const host::ScopedLock lock(m_Mutex);
    if (m_Slot.empty() || m_IsMarked) return;
    if (GetChangedNs() != 0) host::Log("fs: %d changes in %s were not committed: dropped", static_cast<int>(m_Changes.size()), m_Folder.c_str());
    Clear();
}

void SaveJournal::Clear() {
    m_Changes.clear();
    m_IsMarked = false;
    m_ChangedNs.store(0, std::memory_order_release);
    DeleteAny(m_Slot + "/files");
}

// ---- what the running game sees ----

/// Whether a folder above it was removed or made anew, so that the folder's own entry of the name does not count
bool SaveJournal::IsHidden(std::string_view path) const {
    for (std::string above = GetParent(path); !above.empty(); above = GetParent(above)) {
        const auto change = m_Changes.find(above);
        if (change != m_Changes.end() && (change->second.kind != Kind::Folder || change->second.isReplacing)) return true;
    }
    return false;
}

Type SaveJournal::FindLocked(std::string_view path, std::string* pOut, Error* pError) {
    *pError = Error::NotFound;
    *pOut = GetOwn(path);
    if (const auto change = m_Changes.find(path); change != m_Changes.end()) {
        if (change->second.kind == Kind::Removed) return Type::None;
        if (change->second.kind == Kind::Folder) return Type::Folder;
        // (a commit that was interrupted has moved it already)
        const std::string staged = GetStaged(path);
        if (!m_IsMarked || host::GetPathKind(staged.c_str())) *pOut = staged;
        return Type::File;
    }
    return IsHidden(path) ? Type::None : host::GetPathKind(pOut->c_str(), pError).type;
}
Type SaveJournal::Find(std::string_view path, std::string* pOut, Error* pError) {
    const host::ScopedLock lock(m_Mutex);
    return FindLocked(path, pOut, pError);
}

Error SaveJournal::List(std::string_view path, const Visitor& visit) {
    const host::ScopedLock lock(m_Mutex);
    std::string place;
    Error error;
    const Type type = FindLocked(path, &place, &error);
    if (type != Type::Folder) return type == Type::None ? error : Error::NotFound;
    const std::string prefix = path.empty() ? std::string() : std::string(path) + "/";
    const auto change = m_Changes.find(path);
    if (!IsHidden(path) && (change == m_Changes.end() || !change->second.isReplacing)) {
        host::Result<host::Folder> folder = host::Folder::Open(place.c_str());
        if (!folder && folder.GetError() != Error::NotFound) return folder.GetError();   // (a new folder is not there yet)
        for (host::FolderEntry entry; folder && folder->Next(&entry);) {
            if (!m_Changes.contains(prefix + entry.name)) visit(entry.name, entry.kind.type == Type::Folder, entry.size);
        }
        if (folder && folder->GetError() != Error::None) return folder->GetError();
    }
    for (const auto& [changed, how] : m_Changes) {
        if (how.kind == Kind::Removed || GetParent(changed) != path || changed.empty()) continue;
        u64 size = 0;
        if (how.kind == Kind::File) {
            std::string file;
            FindLocked(changed, &file, &error);
            host::Result<host::File> opened = host::File::Open(file.c_str(), OpenMode::Read);
            size = opened ? static_cast<u64>(std::max<int64_t>(opened->GetSize(), 0)) : 0;
        }
        visit(changed.c_str() + prefix.size(), how.kind == Kind::Folder, size);
    }
    return Error::None;
}

// ---- its changes ----

void SaveJournal::Mark(std::string_view path, Kind kind) {
    const auto old = m_Changes.find(path);
    const bool wasRemoved = old != m_Changes.end() && (old->second.kind == Kind::Removed || old->second.isReplacing);
    m_Changes.insert_or_assign(std::string(path), Change{kind, wasRemoved});
    m_ChangedNs.store(GetNow(), std::memory_order_release);
}

/// The place for a new file, and the folders above it, which the game sees too
Error SaveJournal::Stage(std::string_view path) {
    if (const Error error = OpenSlot(); error != Error::None) return error;
    const std::string parent = GetParent(path);
    if (const Error error = MakeIfMissing(m_Slot + "/files"); error != Error::None) return error;
    if (const Error error = MakeFolders(m_Slot + "/files", parent); error != Error::None) return error;
    for (std::string above = parent; !above.empty(); above = GetParent(above)) {
        std::string place;
        Error error;
        const Type type = FindLocked(above, &place, &error);
        if (type == Type::File) return Error::NotFound;
        if (type == Type::None && error != Error::NotFound) return error;
        if (type == Type::None) Mark(above, Kind::Folder);
    }
    return Error::None;
}

Error SaveJournal::CreateFile(std::string_view path, u64 size) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error unfinished = FinishMarked(); unfinished != Error::None) return unfinished;
    std::string place;
    Error error;
    if (FindLocked(path, &place, &error) != Type::None) return Error::Exists;
    if (error != Error::NotFound) return error;
    if ((error = Stage(path)) != Error::None) return error;
    const std::string staged = GetStaged(path);
    {
        host::Result<host::File> file = host::File::Open(staged.c_str(), OpenMode::Write | OpenMode::Create | OpenMode::Truncate);
        if (!file) return file.GetError();
        error = file->Resize(size);
    }
    if (error == Error::None) Mark(path, Kind::File);
    else host::RemoveFile(staged.c_str());
    return error;
}

host::Result<host::File> SaveJournal::ChangeFile(std::string_view path, u64 keptSize) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error unfinished = FinishMarked(); unfinished != Error::None) return unfinished;
    std::string place;
    Error error;
    const Type type = FindLocked(path, &place, &error);
    if (type != Type::File) return type == Type::None ? error : Error::Access;
    const std::string staged = GetStaged(path);
    if (!m_Changes.contains(path)) {
        if ((error = Stage(path)) != Error::None) return error;
        std::string content;
        if (keptSize != 0) error = ReadAll(place, &content);
        if (error == Error::None) error = WriteAll(staged, std::string_view(content).substr(0, keptSize));
        if (error != Error::None) {
            host::RemoveFile(staged.c_str());
            return error;
        }
        Mark(path, Kind::File);
    }
    return host::File::Open(staged.c_str(), OpenMode::Read | OpenMode::Write);
}

Error SaveJournal::DeleteFile(std::string_view path) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error unfinished = FinishMarked(); unfinished != Error::None) return unfinished;
    std::string place;
    Error error;
    const Type type = FindLocked(path, &place, &error);
    if (type != Type::File) return type == Type::None ? error : Error::Access;
    if ((error = Stage(path)) != Error::None) return error;
    if (error = IgnoreMissing(host::RemoveFile(GetStaged(path).c_str())); error != Error::None) return error;
    Mark(path, Kind::Removed);
    return Error::None;
}

Error SaveJournal::RenameFile(std::string_view path, std::string_view newPath) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error unfinished = FinishMarked(); unfinished != Error::None) return unfinished;
    std::string place, other;
    Error error;
    const Type type = FindLocked(path, &place, &error);
    if (type != Type::File) return type == Type::None ? error : Error::Access;
    if (FindLocked(newPath, &other, &error) != Type::None) return Error::Exists;
    if (error != Error::NotFound) return error;
    if ((error = Stage(newPath)) != Error::None) return error;
    const std::string staged = GetStaged(newPath);
    if (m_Changes.contains(path)) {
        error = host::Rename(place.c_str(), staged.c_str(), Replace::Yes);
    } else {
        std::string content;
        error = ReadAll(place, &content);
        if (error == Error::None) error = WriteAll(staged, content);
        if (error != Error::None) host::RemoveFile(staged.c_str());
    }
    if (error != Error::None) return error;
    Mark(newPath, Kind::File);
    Mark(path, Kind::Removed);
    return Error::None;
}

Error SaveJournal::MakeFolder(std::string_view path) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error unfinished = FinishMarked(); unfinished != Error::None) return unfinished;
    std::string place;
    Error error;
    if (FindLocked(path, &place, &error) != Type::None) return Error::Exists;
    if (error != Error::NotFound) return error;
    if ((error = Stage(path)) != Error::None) return error;
    Mark(path, Kind::Folder);
    return Error::None;
}

Error SaveJournal::DeleteFolder(std::string_view path) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error unfinished = FinishMarked(); unfinished != Error::None) return unfinished;
    std::string place;
    Error error;
    const Type type = path.empty() ? Type::File : FindLocked(path, &place, &error);   // (not the mount's own)
    if (type != Type::Folder) return type == Type::None ? error : Error::Access;
    if ((error = Stage(path)) != Error::None) return error;
    if ((error = DeleteAny(GetStaged(path))) != Error::None) return error;
    std::erase_if(m_Changes, [&](const auto& change) { return IsBelow(change.first, path); });
    Mark(path, Kind::Removed);
    return Error::None;
}

// ---- the commit ----

/// The rest of a commit that failed half way comes before any other change
Error SaveJournal::FinishMarked() { return m_IsMarked ? CommitLocked() : Error::None; }

Error SaveJournal::Commit() {
    const host::ScopedLock lock(m_Mutex);
    return CommitLocked();
}
Error SaveJournal::CommitLocked() {
    if (m_Changes.empty()) return Error::None;
    if (!m_IsMarked) {
        std::set<std::string> folders{m_Slot + "/files", m_Slot};
        for (const auto& [path, change] : m_Changes) {
            if (change.kind != Kind::File) continue;
            if (const Error error = FlushFile(GetStaged(path)); error != Error::None) return error;
            for (std::string above = GetParent(path); !above.empty(); above = GetParent(above)) folders.insert(GetStaged(above));
        }
        for (const std::string& folder : folders) {
            if (const Error error = IgnoreMissing(host::FlushFolder(folder.c_str())); error != Error::None) return error;
        }
    }
    const host::File moves = LockMoves(m_Staging);
    if (!moves) return Error::TimedOut;
    if (!m_IsMarked) {
        if (const Error error = FinishOthers(); error != Error::None) return error;
        if (const Error error = Write(); error != Error::None) return error;
        m_IsMarked = true;
        if (const Error error = host::FlushFolder(m_Slot.c_str()); error != Error::None) return error;
    }
    const bool isMoving = static_cast<bool>(host::GetPathKind((m_Slot + "/moves").c_str()));
    if (const Error error = Apply(m_Folder, m_Slot, m_Changes, isMoving ? Step::Moves : Step::Removals); error != Error::None) return error;
    Clear();
    return Error::None;
}

}  // namespace nn::fs::detail
