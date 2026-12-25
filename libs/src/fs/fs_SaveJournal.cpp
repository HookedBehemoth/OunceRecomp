#include "fs_SaveJournal.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <utility>

#include "host/host_Clock.h"
#include "host/host_Log.h"
#include "host/host_Notice.h"
#include "host/host_Process.h"

namespace nn::fs::detail {

namespace {

using host::Error;
using host::OpenMode;
using host::PathKind;
using host::Replace;
using Type = host::PathKind::Type;
using Lock = host::File::Lock;

constexpr char kHead[] = "ounce save commit 2\n";
constexpr char kNew[] = ".ounce-new";   // (a copy beside the file that it will replace)
constexpr int kMostSlots = 16;          // (processes at once on one save folder)

std::string GetParent(std::string_view path) {
    const size_t slash = path.rfind('/');
    return std::string(slash == path.npos ? std::string_view() : path.substr(0, slash));
}
bool IsBelow(std::string_view path, std::string_view folder) {
    return folder.empty() || (path.size() > folder.size() && path.starts_with(folder) && path[folder.size()] == '/');
}

Error IgnoreMissing(Error error) { return error == Error::NotFound ? Error::None : error; }
Error MakeIfMissing(const std::string& path) {
    const Error error = host::MakeFolder(path.c_str());
    return error == Error::Exists ? Error::None : error;
}
/// The folders of `path` below `root`, those that are missing
Error MakeFolders(const std::string& root, std::string_view path) {
    for (size_t slash = 0; slash != path.npos && !path.empty();) {
        slash = path.find('/', slash != 0 ? slash + 1 : 0);
        if (const Error error = MakeIfMissing(root + "/" + std::string(path.substr(0, slash))); error != Error::None) return error;
    }
    return Error::None;
}

Error DeleteAny(const std::string& path);
/// The whole of a folder: the first error, if something stays
Error DeleteTree(const std::string& path) {
    Error first = Error::None;
    if (host::Result<host::Folder> folder = host::Folder::Open(path.c_str())) {
        for (host::FolderEntry entry; folder->Next(&entry);) {
            const Error error = DeleteAny(path + "/" + entry.name);
            if (first == Error::None) first = error;
        }
    }
    const Error error = IgnoreMissing(host::RemoveFolder(path.c_str()));
    return first != Error::None ? first : error;
}
/// Whatever is there; a link itself, not what it points to
Error DeleteAny(const std::string& path) {
    const PathKind kind = host::GetPathKind(path.c_str());
    if (kind.type == Type::Folder && !kind.isLink) return DeleteTree(path);
    const Error error = IgnoreMissing(host::RemoveFile(path.c_str()));
    return error != Error::None && kind.type == Type::Folder ? IgnoreMissing(host::RemoveFolder(path.c_str())) : error;   // (Windows: a link to a folder is one)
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
/// A new file of that content, whole and on the disk, in place of what is there
Error Replaced(const std::string& path, std::string_view content) {
    const std::string copy = path + kNew;
    Error error = WriteAll(copy, content);
    if (error == Error::None) error = FlushFile(copy);
    if (error == Error::None) error = host::Rename(copy.c_str(), path.c_str(), Replace::Yes);
    if (error != Error::None) host::RemoveFile(copy.c_str());
    return error;
}

/// The file that a path of the save folder stands for. A link to a file stays one (a program that keeps saves in step has made it)
Error GetTarget(const std::string& own, std::string* pOut) {
    *pOut = own;
    Error looked;
    const PathKind kind = host::GetPathKind(own.c_str(), &looked);
    if (IgnoreMissing(looked) != Error::None || !kind.isLink || kind.type != Type::File) return IgnoreMissing(looked);
    char path[4096];
    const Error error = host::GetRealPath(own.c_str(), path, sizeof(path));
    if (error == Error::None) *pOut = path;
    return error;
}
u64 GetHash(std::string_view text) {
    u64 hash = 0xCBF29CE484222325;
    for (const char c : text) hash = (hash ^ static_cast<u8>(c)) * 0x100000001B3;
    return hash;
}
std::string ToHex(u64 value) {
    char text[20];
    std::snprintf(text, sizeof(text), "%016" PRIx64, value);
    return text;
}

}  // namespace

// ---- the marker ----

/// "number <n>", then for each path "<what> <before> <after> <path>", `what` "remove" or "put"; before and after: "none",
/// "folder", "link", or "<size>:<hash>" of a file. Then the hash of it all
std::string SaveJournal::Marker::ToText() const {
    const auto say = [](const Digest& digest) -> std::string {
        switch (digest.kind) {
        case Digest::Kind::None: return "none";
        case Digest::Kind::Folder: return "folder";
        case Digest::Kind::Link: return "link";
        default: return std::to_string(digest.size) + ":" + ToHex(digest.hash);
        }
    };
    std::string text = std::string(kHead) + "number " + std::to_string(number) + "\n";
    const auto add = [&](const char* pWhat, const Entry& entry) { text += std::string(pWhat) + " " + say(entry.before) + " " + say(entry.after) + " " + entry.path + "\n"; };
    for (const std::string& path : removals) add("remove", entries.at(path));
    for (const auto& [path, entry] : entries) {
        if (entry.after.kind != Digest::Kind::None) add("put", entry);
    }
    return text + "end " + ToHex(GetHash(text)) + "\n";
}

bool SaveJournal::Marker::Parse(const std::string& text) {
    constexpr size_t kEndLength = 4 + 16 + 1;
    if (!text.starts_with(kHead) || text.size() < sizeof(kHead) + kEndLength) return false;
    const std::string_view body = std::string_view(text).substr(0, text.size() - kEndLength);
    if (std::string_view(text).substr(body.size()) != "end " + ToHex(GetHash(body)) + "\n") return false;
    const auto read = [](std::string_view word) -> Digest {
        if (word == "none") return {};
        if (word == "folder") return {Digest::Kind::Folder};
        if (word == "link") return {Digest::Kind::Link};
        const std::string copy(word);
        char* pEnd;
        const u64 size = std::strtoull(copy.c_str(), &pEnd, 10);
        return {Digest::Kind::File, size, *pEnd == ':' ? std::strtoull(pEnd + 1, nullptr, 16) : 0};
    };
    for (size_t start = sizeof(kHead) - 1; start < body.size();) {
        const size_t end = body.find('\n', start);
        std::string_view line = body.substr(start, end - start);
        const auto take = [&] {
            const size_t space = line.find(' ');
            const std::string_view word = line.substr(0, space);
            line.remove_prefix(space == line.npos ? line.size() : space + 1);
            return word;
        };
        const std::string_view what = take();
        if (what == "number") {
            number = std::strtoull(std::string(line).c_str(), nullptr, 10);
        } else {
            const Digest before = read(take()), after = read(take());
            const std::string path(line);
            if (what == "remove") removals.push_back(path);
            entries.insert_or_assign(path, Entry{path, before, after});
        }
        start = end + 1;
    }
    return true;
}

PathKind SaveJournal::Look(const std::string& own, Error* pError) const {
    const PathKind kind = host::GetPathKind(own.c_str(), pError);
    if (kind.type != Type::None || *pError != Error::NotFound) return kind;
    // (a disk or a share that is gone is not an empty save)
    if (host::GetPathKind(m_Folder.c_str()).type != Type::Folder) *pError = Error::Failed;
    if (!own.starts_with(m_Folder + "/")) return kind;
    for (size_t end = m_Folder.size() + 1; end != own.npos;) {
        end = own.find('/', end + 1);
        const PathKind part = host::GetPathKind(own.substr(0, end).c_str());
        if (part.type != Type::None) continue;
        if (part.isLink) *pError = Error::LostLink;
        break;
    }
    return kind;
}

Error SaveJournal::ReadDigest(const std::string& path, Digest* pOut) const {
    *pOut = {};
    Error error;
    const PathKind kind = Look(path, &error);
    if (kind.type == Type::None) return IgnoreMissing(error);
    if (kind.type == Type::Folder) {
        pOut->kind = kind.isLink ? Digest::Kind::Link : Digest::Kind::Folder;
        return Error::None;
    }
    std::string content;
    if ((error = ReadAll(path, &content)) != Error::None) return error;
    *pOut = {Digest::Kind::File, content.size(), GetHash(content)};
    return Error::None;
}

/// Whether each path is as it was before the commit, or as it will be after it: nothing else has changed the save since
Error SaveJournal::Verify(const std::string& slot, const Marker& marker, bool* pIsCurrent) {
    *pIsCurrent = false;
    for (const auto& [path, entry] : marker.entries) {
        Digest now, staged;
        if (const Error error = ReadDigest(m_Folder + "/" + path, &now); error != Error::None) return error;
        // (what goes and what comes in its place are two steps: nothing is there between them)
        const bool isBetween = now.kind == Digest::Kind::None && std::ranges::find(marker.removals, path) != marker.removals.end();
        if (now != entry.before && now != entry.after && !isBetween) return Error::None;
        if (entry.before.kind == Digest::Kind::Folder && now.kind == Digest::Kind::Folder) {   // (one that goes, with all that was in it)
            host::Result<host::Folder> folder = host::Folder::Open((m_Folder + "/" + path).c_str());
            if (!folder) return folder.GetError();
            for (host::FolderEntry in; folder->Next(&in);) {
                if (!marker.entries.contains(path + "/" + in.name) && !std::string_view(in.name).ends_with(kNew)) return Error::None;
            }
            if (folder->GetError() != Error::None) return folder->GetError();
        }
        if (now == entry.after || entry.after.kind != Digest::Kind::File) continue;
        if (const Error error = ReadDigest(slot + "/files/" + path, &staged); error != Error::None) return error;
        if (staged != entry.after) return Error::None;
    }
    *pIsCurrent = true;
    return Error::None;
}

/// From its start, however often a part of it was done before
Error SaveJournal::DoMarker(const std::string& slot, const Marker& marker) {
    // (the marker's name, before anything that it is needed for)
    if (const Error error = host::FlushFolder(slot.c_str()); error != Error::None) return error;
    std::set<std::string> touched;   // (the folders whose entries change)
    for (const std::string& path : marker.removals) {
        const Marker::Entry& entry = marker.entries.at(path);
        const std::string own = m_Folder + "/" + path;
        touched.insert(GetParent(own));
        // (what comes in its place is there already)
        if (entry.after.kind != Digest::Kind::None) {
            Digest now;
            if (const Error error = ReadDigest(own, &now); error != Error::None) return error;
            if (now == entry.after) continue;
        }
        Error error = MakeFolders(slot, "gone/" + GetParent(path));
        const std::string gone = slot + "/gone/" + path;
        if (error == Error::None && entry.before.kind == Digest::Kind::File) error = IgnoreMissing(host::Rename((slot + "/old/" + path).c_str(), gone.c_str(), Replace::Yes));
        if (error != Error::None) return error;
        if (entry.before.kind == Digest::Kind::Link && host::Rename(own.c_str(), gone.c_str(), Replace::No) == Error::None) continue;
        error = entry.before.kind == Digest::Kind::Folder ? IgnoreMissing(host::RemoveFolder(own.c_str())) : DeleteAny(own);
        if (error != Error::None) return error;
    }
    for (const auto& [path, entry] : marker.entries) {
        if (entry.after.kind == Digest::Kind::None) continue;
        const std::string own = m_Folder + "/" + path;
        const std::string folder = entry.after.kind == Digest::Kind::Folder ? path : GetParent(path);
        if (const Error error = MakeFolders(m_Folder, folder); error != Error::None) return error;
        for (std::string above = folder;; above = GetParent(above)) {
            touched.insert(above.empty() ? m_Folder : m_Folder + "/" + above);
            if (above.empty()) break;
        }
        if (entry.after.kind == Digest::Kind::Folder) continue;
        std::string target;
        Error error = GetTarget(own, &target);
        if (error != Error::None) return error;
        touched.insert(GetParent(target));
        // (moved by a try before. Or the save is long done, and a power cut brought its marker back: the staged file is the next one's
        // then, and may be half written)
        Digest now, staged;
        if ((error = ReadDigest(own, &now)) != Error::None) return error;
        if (now == entry.after) continue;
        const std::string move = slot + "/moves/" + path, staging = slot + "/files/" + path;
        if ((error = ReadDigest(move, &staged)) != Error::None) return error;
        if (staged == entry.after && target == own) {
            error = host::Rename(move.c_str(), own.c_str(), Replace::Yes);
            if (error == Error::None) continue;
            if (error != Error::Failed) return error;   // (Failed: another disk, by a link to a folder)
        }
        // A link's target, or a try before had moved it and something undid that: a copy beside the target first
        if ((error = IgnoreMissing(host::RemoveFile(move.c_str()))) != Error::None) return error;
        std::string content;
        if ((error = ReadDigest(staging, &staged)) != Error::None || (error = ReadAll(staging, &content)) != Error::None) return error;
        if (staged != entry.after) return Error::Failed;
        if ((error = Replaced(target, content)) != Error::None) return error;
    }
    for (const std::string& folder : touched) {
        if (const Error error = IgnoreMissing(host::FlushFolder(folder.c_str())); error != Error::None) return error;
    }
    if (const Error error = IgnoreMissing(host::RemoveFile((slot + "/commit").c_str())); error != Error::None) return error;
    host::FlushFolder(slot.c_str());   // (the save is whole now, whatever this says: a marker that comes back finds nothing to do)
    return Error::None;
}

// ---- the staging folder ----

Error SaveJournal::Fail(Error error, std::string problem) {
    m_Problem = std::move(problem) + ": " + host::GetErrorText(error);
    return error;
}
std::string SaveJournal::GetProblem() {
    const host::ScopedLock lock(m_Mutex);
    return m_Problem;
}

/// The save folder's file system has no locks: one process at a time then, from before it touches anything there
Error SaveJournal::LockElsewhere() {
    if (m_OtherLock) return Error::None;
    char folder[1024];
    if (!host::GetTemporaryFolder(folder, sizeof(folder))) return Fail(Error::Failed, "the save folder's file system has no locks, and there is no other place for one");
    const std::string path = std::string(folder) + "/ounce-save-" + ToHex(GetHash(m_Staging)) + ".lock";
    host::Result<host::File> other = host::File::Open(path.c_str(), OpenMode::Read | OpenMode::Write | OpenMode::Create);
    if (!other) return Fail(other.GetError(), "the save folder's file system has no locks, and " + path + " cannot be opened");
    if (other->TryLock() == Lock::Held) return Fail(Error::TimedOut, "OunceRecomp runs already with this save folder, whose file system has no locks: only one can");
    m_OtherLock = std::move(*other);
    return Error::None;
}
/// One process at a time moves files into a save folder
host::Result<host::File> SaveJournal::LockMoves() {
    constexpr int kTries = 100;
    constexpr s64 kPauseNs = 10000000;
    const std::string path = m_Staging + "/moves.lock";
    for (int i = 0; i < kTries; ++i) {
        if (i != 0) host::SleepNs(kPauseNs);
        host::Result<host::File> file = host::File::Open(path.c_str(), OpenMode::Read | OpenMode::Write | OpenMode::Create);
        if (!file) return Fail(file.GetError(), path + " cannot be opened");
        const Lock state = file->TryLock();
        if (state == Lock::Held) continue;
        if (state == Lock::NotSupported) {
            if (const Error error = LockElsewhere(); error != Error::None) return error;
        }
        return file;
    }
    return Fail(Error::TimedOut, "another program holds " + path);
}
u64 SaveJournal::TakeNumber(host::File& moves) {
    char text[24] = {};
    moves.ReadAt(std::as_writable_bytes(std::span(text, sizeof(text) - 1)), 0);
    const u64 number = std::strtoull(text, nullptr, 10) + 1;
    const std::string next = std::to_string(number);
    moves.WriteAt(std::as_bytes(std::span(next)), 0);
    return number;
}

/// The save folder without what a commit has done in it: whole the one before again, but for what something else changed. It can
/// be done again from its start, as the commit can
Error SaveJournal::PutBack(const std::string& slot, const Marker& marker) {
    const auto isThere = [&](const char* pPart, const std::string& path) {
        const PathKind kind = host::GetPathKind((slot + pPart + path).c_str());
        return kind.type != Type::None || kind.isLink;
    };
    // (a file or a link that the commit removed is in gone/, one that it moved is not in moves/ any more)
    const bool hasBegun = std::ranges::any_of(marker.entries, [&](const auto& one) {
        return isThere("/gone/", one.first) || (one.second.before != one.second.after && one.second.after.kind == Digest::Kind::File && !isThere("/moves/", one.first));
    });
    std::vector<const Marker::Entry*> done;
    for (const auto& [path, entry] : marker.entries) {
        Digest now;
        if (const Error error = ReadDigest(m_Folder + "/" + path, &now); error != Error::None) return error;
        const bool isRemoved = entry.before.kind != Digest::Kind::None && now.kind == Digest::Kind::None;
        if (entry.before == entry.after || (now != entry.after && !isRemoved)) continue;
        const bool isFolder = (isRemoved ? entry.before.kind : entry.after.kind) == Digest::Kind::Folder;   // (it tells nothing by itself)
        if (isFolder ? hasBegun : isRemoved ? isThere("/gone/", path) : !isThere("/moves/", path)) done.push_back(&entry);
    }
    // (what came goes, a folder after what is in it: one that holds something else stays)
    for (auto entry = done.rbegin(); entry != done.rend(); ++entry) {
        const std::string own = m_Folder + "/" + (*entry)->path;
        if ((*entry)->after.kind == Digest::Kind::None || (*entry)->before.kind == (*entry)->after.kind) continue;
        const Error error = (*entry)->after.kind == Digest::Kind::Folder ? host::RemoveFolder(own.c_str()) : host::RemoveFile(own.c_str());
        if (error != Error::None && error != Error::NotFound && error != Error::NotEmpty) return error;
    }
    for (const Marker::Entry* pEntry : done) {
        if (pEntry->before.kind == Digest::Kind::Folder) {
            if (const Error error = MakeFolders(m_Folder, pEntry->path); error != Error::None) return error;
        } else if (pEntry->before.kind == Digest::Kind::File) {
            std::string content, target;
            Error error = ReadAll(slot + (isThere("/gone/", pEntry->path) ? "/gone/" : "/old/") + pEntry->path, &content);
            if (error == Error::None) error = MakeFolders(m_Folder, GetParent(pEntry->path));
            if (error == Error::None) error = GetTarget(m_Folder + "/" + pEntry->path, &target);
            if (error == Error::None) error = Replaced(target, content);
            if (error != Error::None) return error;
        } else if (pEntry->before.kind == Digest::Kind::Link) {
            const Error error = host::Rename((slot + "/gone/" + pEntry->path).c_str(), (m_Folder + "/" + pEntry->path).c_str(), Replace::No);
            if (error != Error::None) return error;
        }
    }
    return Error::None;
}

/// Keeps a commit that is not done, with all its files, and what it had replaced
Error SaveJournal::SetAside(const std::string& slot, const Marker* pMarker, const char* pWhy) {
    constexpr s64 kShownNs = 30000000000;
    std::string kept;
    Error error = pMarker ? PutBack(slot, *pMarker) : Error::None;
    if (error != Error::None) return Fail(error, "the save folder cannot be put back to how it was before the unfinished save in " + slot);
    int number = 1;
    do kept = m_Staging + "/superseded." + std::to_string(number++);
    while (host::GetPathKind((kept + "/commit").c_str()));   // (one without it: a try before was cut)
    error = MakeIfMissing(kept);
    // (the marker last: until then the whole is where it was)
    for (const char* pPart : {"/old", "/gone", "/files"}) {
        if (error == Error::None) error = IgnoreMissing(host::Rename((slot + pPart).c_str(), (kept + pPart).c_str(), Replace::No));
    }
    if (error == Error::None) error = host::Rename((slot + "/commit").c_str(), (kept + "/commit").c_str(), Replace::No);
    if (error != Error::None) return Fail(error, "the unfinished save in " + slot + " cannot be moved to " + kept);
    host::Log("fs: an unfinished save is not used: %s. It is kept in %s", pWhy, kept.c_str());
    if (m_IsPlayers) host::SetNotice(("An unfinished save was not used: " + std::string(pWhy) + ". It is kept in " + kept).c_str(), kShownNs);
    return Error::None;
}

/// What an ended process changed and never committed. Its lock is held
Error SaveJournal::DropUncommitted(const std::string& slot) {
    if (host::GetPathKind((slot + "/files").c_str())) host::Log("fs: changes in %s/files were never committed: dropped", slot.c_str());
    host::RemoveFile((slot + "/commit.new").c_str());
    for (const char* pPart : {"/files", "/moves", "/old", "/gone"}) {
        if (const Error error = DeleteAny(slot + pPart); error != Error::None) return Fail(error, slot + pPart + " cannot be removed");
    }
    return Error::None;
}

/// The commits that other processes left, the oldest first. There is none after a success
Error SaveJournal::FinishOthers() {
    struct Left {
        std::string slot;
        host::File lock;
        Marker marker;
    };
    std::map<u64, Left> left;
    for (int i = 1; i <= kMostSlots; ++i) {
        const std::string slot = m_Staging + "/" + std::to_string(i), path = slot + "/commit";
        Error error;
        if (slot == m_Slot || (!host::GetPathKind(path.c_str(), &error) && error == Error::NotFound)) continue;
        if (error != Error::None) return Fail(error, path + " cannot be read");
        host::Result<host::File> lock = host::File::Open((slot + "/lock").c_str(), OpenMode::Read | OpenMode::Write | OpenMode::Create);
        if (!lock) return Fail(lock.GetError(), slot + "/lock cannot be opened");
        if (lock->TryLock() == Lock::Held) return Fail(Error::TimedOut, "another program that uses the save folder has not finished its save in " + slot);
        std::string text;
        if ((error = ReadAll(path, &text)) != Error::None) return Fail(error, path + " cannot be read");
        Marker marker;
        if (!marker.Parse(text)) {   // (it has its name only once it was whole on the disk)
            if ((error = SetAside(slot, nullptr, "it is damaged, and the save folder may hold a part of it")) != Error::None) return error;
            continue;
        }
        u64 number = marker.number;
        while (left.contains(number)) ++number;
        left.insert({number, Left{slot, std::move(*lock), std::move(marker)}});
    }
    for (auto& [number, one] : left) {
        bool isCurrent;
        Error error = Verify(one.slot, one.marker, &isCurrent);
        if (error == Error::None && !isCurrent) {
            if ((error = SetAside(one.slot, &one.marker, "the save folder was changed after it")) != Error::None) return error;
            continue;
        }
        if (error == Error::None) {
            host::Log("fs: finishing save %llu, %d changes, in %s", static_cast<unsigned long long>(one.marker.number), static_cast<int>(one.marker.entries.size()), m_Folder.c_str());
            error = DoMarker(one.slot, one.marker);
        }
        if (error != Error::None) return Fail(error, "the unfinished save in " + one.slot + " cannot be finished");
        for (const char* pPart : {"/files", "/moves", "/old", "/gone"}) DeleteAny(one.slot + pPart);
    }
    return Error::None;
}

Error SaveJournal::Recover() {
    const host::ScopedLock lock(m_Mutex);
    Error error;
    if (!host::GetPathKind(m_Staging.c_str(), &error)) return error == Error::NotFound ? Error::None : Fail(error, m_Staging + " cannot be looked at");
    const host::Result<host::File> moves = LockMoves();
    return moves ? FinishOthers() : moves.GetError();
}

Error SaveJournal::Open() {
    const host::ScopedLock lock(m_Mutex);
    return OpenLocked();
}
Error SaveJournal::OpenLocked() {
    if (!m_Slot.empty()) return Error::None;
    Error error = MakeIfMissing(m_Staging);
    if (error == Error::None) error = host::FlushFolder(GetParent(m_Staging).c_str());
    if (error != Error::None) return Fail(error, "a save is written to " + m_Staging + " first, beside the save folder, and that folder cannot be made");
    const host::Result<host::File> moves = LockMoves();
    if (!moves) return moves.GetError();
    if ((error = FinishOthers()) != Error::None) return error;
    for (int i = 1; i <= kMostSlots; ++i) {
        const std::string slot = m_Staging + "/" + std::to_string(i);
        error = MakeIfMissing(slot);
        if (error == Error::None) error = host::FlushFolder(m_Staging.c_str());
        if (error != Error::None) return Fail(error, slot + " cannot be made");
        host::Result<host::File> lock = host::File::Open((slot + "/lock").c_str(), OpenMode::Read | OpenMode::Write | OpenMode::Create);
        if (!lock) return Fail(lock.GetError(), slot + "/lock cannot be opened");
        if (lock->TryLock() == Lock::Held) continue;   // (another process's)
        if ((error = DropUncommitted(slot)) != Error::None) return error;
        m_Lock = std::move(*lock);
        m_Slot = slot;
        return Error::None;
    }
    return Fail(Error::Failed, "too many programs use the save folder");
}

SaveJournal::~SaveJournal() {
    const host::ScopedLock lock(m_Mutex);
    if (m_Slot.empty() || m_IsMarked) return;
    if (GetChangedNs() != 0) host::Log("fs: %d changes in %s were not committed: dropped", static_cast<int>(m_Changes.size()), m_Folder.c_str());
    Clear();
}

void SaveJournal::Clear() {
    m_Changes.clear();
    m_Holes.clear();
    m_Marker = {};
    m_IsMarked = false;
    m_ChangedNs.store(0, std::memory_order_release);
    for (const char* pPart : {"/files", "/moves", "/old", "/gone"}) DeleteAny(m_Slot + pPart);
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
    if (IsHidden(path)) return Type::None;
    return Look(*pOut, pError).type;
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
    m_Holes.erase(std::string(path));
    Touch();
}
void SaveJournal::Touch() { m_ChangedNs.store(host::NowNs(), std::memory_order_release); }

void SaveJournal::NoteWrite(std::string_view path, u64 offset, u64 size, Error error) {
    const host::ScopedLock lock(m_Mutex);
    Touch();
    const auto hole = m_Holes.find(path);
    if (error == Error::None && !m_Changes.contains(path)) error = Error::Failed, size = 0;   // (its staged file is gone, and the write with it)
    if (error != Error::None) {
        if (hole == m_Holes.end()) m_Holes.insert({std::string(path), {error, offset, offset + size}});
        else hole->second = {error, std::min(hole->second.start, offset), std::max(hole->second.end, offset + size)};
    } else if (hole != m_Holes.end() && !hole->second.isOfSize) {
        const u64 end = offset + size;
        Hole& left = hole->second;
        if (offset <= left.start) left.start = std::max(left.start, end);
        else if (end >= left.end) left.end = std::min(left.end, offset);
        if (left.start >= left.end) m_Holes.erase(hole);
    }
}
void SaveJournal::NoteResize(std::string_view path, u64 size, Error error) {
    const host::ScopedLock lock(m_Mutex);
    Touch();
    const auto hole = m_Holes.find(path);
    if (error != Error::None) {
        m_Holes.insert_or_assign(std::string(path), Hole{error, 0, ~u64{0}, true});
    } else if (hole != m_Holes.end()) {
        hole->second.end = std::min(hole->second.end, size);
        if (hole->second.isOfSize || hole->second.start >= hole->second.end) m_Holes.erase(hole);
    }
}
bool SaveJournal::HasWholeSave() {
    const host::ScopedLock lock(m_Mutex);
    if (m_IsMarked) return false;
    host::Result<host::Folder> folder = host::Folder::Open(m_Folder.c_str());
    host::FolderEntry entry;
    return folder && folder->Next(&entry);
}
void SaveJournal::NoteFailedFlush(std::string_view path) {
    const host::ScopedLock lock(m_Mutex);
    if (const auto change = m_Changes.find(path); change != m_Changes.end()) change->second.isFlushLost = true;
}
void SaveJournal::AddOpenFiles(int count) {
    const host::ScopedLock lock(m_Mutex);
    m_OpenCount.fetch_add(count, std::memory_order_acq_rel);
}

/// The place for a new file, and the folders above it, which the game sees too
/// The staging's troubles are no answers to the game: "not there" would be the save's
static Error ToRefusal(Error error) { return error == Error::NotFound || error == Error::Exists || error == Error::NotEmpty ? Error::Failed : error; }

/// Whether something removed what is staged, while the game runs
bool SaveJournal::IsStagingLost() const {
    if (m_Slot.empty()) return false;
    const auto isGone = [](const std::string& path) {
        Error error;
        return !host::GetPathKind(path.c_str(), &error) && error == Error::NotFound;
    };
    if (isGone(m_Slot + "/lock")) return true;
    return !m_IsMarked && std::ranges::any_of(m_Changes, [&](const auto& change) { return change.second.kind == Kind::File && isGone(GetStaged(change.first)); });
}

/// Before each change: the rest of a commit that failed half way, and a staging folder that is there
Error SaveJournal::Begin() {
    constexpr s64 kShownNs = 30000000000;
    if (IsStagingLost()) {
        host::Log("fs: %s was removed while the game runs: what was not saved yet, %d changes, is lost", m_Slot.c_str(), static_cast<int>(m_Changes.size()));
        const bool hasLost = !m_Changes.empty();
        if (hasLost && m_IsPlayers) host::SetNotice(("Something removed " + m_Staging + ": the game's last save is lost. Please save again.").c_str(), kShownNs);
        m_Slot.clear();
        m_Lock = {};
        m_Changes.clear();
        m_Holes.clear();
        m_Marker = {};
        m_IsMarked = false;
        m_ChangedNs.store(0, std::memory_order_release);
        if (hasLost) return Error::Failed;   // (the game tries again, from its file's start)
    }
    return ToRefusal(FinishMarked());
}

Error SaveJournal::Stage(std::string_view path) {
    if (const Error error = OpenLocked(); error != Error::None) return ToRefusal(error);
    const std::string parent = GetParent(path);
    if (const Error error = MakeIfMissing(m_Slot + "/files"); error != Error::None) return ToRefusal(error);
    if (const Error error = MakeFolders(m_Slot + "/files", parent); error != Error::None) return ToRefusal(error);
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
    if (const Error refused = Begin(); refused != Error::None) return refused;
    std::string place;
    Error error;
    if (FindLocked(path, &place, &error) != Type::None) return Error::Exists;
    if (error != Error::NotFound) return error;
    if ((error = Stage(path)) != Error::None) return error;
    const std::string staged = GetStaged(path);
    {
        host::Result<host::File> file = host::File::Open(staged.c_str(), OpenMode::Write | OpenMode::Create | OpenMode::Truncate);
        if (!file) return ToRefusal(file.GetError());
        error = file->Resize(size);
    }
    if (error == Error::None) Mark(path, Kind::File);
    else host::RemoveFile(staged.c_str());
    return ToRefusal(error);
}

host::Result<host::File> SaveJournal::ChangeFile(std::string_view path, u64 keptSize) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error refused = Begin(); refused != Error::None) return refused;
    std::string place;
    Error error;
    const Type type = FindLocked(path, &place, &error);
    if (type != Type::File) return type == Type::None ? error : Error::Access;
    if (!m_Changes.contains(path)) {
        if ((error = Stage(path)) != Error::None) return error;
        const std::string staged = GetStaged(path);
        std::string content;
        if (keptSize != 0) error = ReadAll(place, &content);
        if (error == Error::None) error = WriteAll(staged, std::string_view(content).substr(0, keptSize));
        if (error != Error::None) {
            host::RemoveFile(staged.c_str());
            error = ToRefusal(error);
            m_Holes.insert_or_assign(std::string(path), Hole{error, 0, 0});   // (closed below)
            return error;
        }
        Mark(path, Kind::File);   // (its hole goes with it)
    }
    host::Result<host::File> file = host::File::Open(GetStaged(path).c_str(), OpenMode::Read | OpenMode::Write);
    if (!file) return ToRefusal(file.GetError());
    return file;
}

Error SaveJournal::DeleteFile(std::string_view path) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error refused = Begin(); refused != Error::None) return refused;
    std::string place;
    Error error;
    const Type type = FindLocked(path, &place, &error);
    if (type != Type::File) return type == Type::None ? error : Error::Access;
    if ((error = Stage(path)) != Error::None) return error;
    if (error = IgnoreMissing(host::RemoveFile(GetStaged(path).c_str())); error != Error::None) return ToRefusal(error);
    Mark(path, Kind::Removed);
    return Error::None;
}

Error SaveJournal::RenameFile(std::string_view path, std::string_view newPath) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error refused = Begin(); refused != Error::None) return refused;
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
    if (error != Error::None) return ToRefusal(error);
    const auto hole = m_Holes.find(path);
    const Hole moved = hole != m_Holes.end() ? hole->second : Hole{};
    Mark(newPath, Kind::File);
    Mark(path, Kind::Removed);
    if (moved.error != Error::None) m_Holes.insert_or_assign(std::string(newPath), moved);
    return Error::None;
}

Error SaveJournal::MakeFolder(std::string_view path) {
    const host::ScopedLock lock(m_Mutex);
    if (const Error refused = Begin(); refused != Error::None) return refused;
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
    if (const Error refused = Begin(); refused != Error::None) return refused;
    std::string place;
    Error error;
    const Type type = path.empty() ? Type::File : FindLocked(path, &place, &error);   // (not the mount's own)
    if (type != Type::Folder) return type == Type::None ? error : Error::Access;
    if ((error = Stage(path)) != Error::None) return error;
    if ((error = DeleteAny(GetStaged(path))) != Error::None) return ToRefusal(error);
    std::erase_if(m_Changes, [&](const auto& change) { return IsBelow(change.first, path); });
    std::erase_if(m_Holes, [&](const auto& hole) { return IsBelow(hole.first, path); });
    Mark(path, Kind::Removed);
    return Error::None;
}

// ---- the commit ----

/// What of the save folder's own is at the path and below it, and will not be: a folder after what is in it
Error SaveJournal::AddRemovals(const std::string& path, Marker* pOut) {
    const std::string own = GetOwn(path);
    Digest before;
    if (const Error error = ReadDigest(own, &before); error != Error::None) return error;
    if (before.kind == Digest::Kind::Folder) {
        host::Result<host::Folder> folder = host::Folder::Open(own.c_str());
        if (!folder) return folder.GetError();
        for (host::FolderEntry entry; folder->Next(&entry);) {
            if (const Error error = AddRemovals(path + "/" + entry.name, pOut); error != Error::None) return error;
        }
        if (folder->GetError() != Error::None) return folder->GetError();
    }
    // (a file gives way to a file by the rename, and a folder that comes back stays)
    const auto change = m_Changes.find(path);
    const Digest::Kind after = change == m_Changes.end() || change->second.kind == Kind::Removed ? Digest::Kind::None
                             : change->second.kind == Kind::Folder                              ? Digest::Kind::Folder
                                                                                                : Digest::Kind::File;
    if (before.kind == after) return Error::None;
    if (before.kind == Digest::Kind::None) return Error::None;
    pOut->removals.push_back(path);
    pOut->entries.insert({path, {path, before, {}}});
    return Error::None;
}

Error SaveJournal::MakeMarker(Marker* pOut) {
    for (const auto& [path, change] : m_Changes) {
        if (change.kind != Kind::Removed && !change.isReplacing) continue;
        if (const Error error = AddRemovals(path, pOut); error != Error::None) return error;
    }
    for (const auto& [path, change] : m_Changes) {
        if (change.kind == Kind::Removed) continue;
        const auto [entry, isNew] = pOut->entries.insert({path, {path, {}, {}}});
        if (isNew) {
            if (const Error error = ReadDigest(GetOwn(path), &entry->second.before); error != Error::None) return error;
        }
        if (change.kind == Kind::Folder) entry->second.after.kind = Digest::Kind::Folder;
        else if (const Error error = ReadDigest(GetStaged(path), &entry->second.after); error != Error::None) return error;
        if (change.kind == Kind::File && entry->second.after.kind != Digest::Kind::File) return Error::Failed;
    }
    return Error::None;
}

Error SaveJournal::FlushStaged() {
    std::set<std::string> folders{m_Slot + "/files"};
    for (auto& [path, change] : m_Changes) {
        if (change.kind != Kind::File) continue;
        const std::string staged = GetStaged(path);
        if (std::exchange(change.isFlushLost, false)) {
            std::string content;
            Error error = ReadAll(staged, &content);
            if (error == Error::None) error = Replaced(staged, content);
            if (error != Error::None) {
                change.isFlushLost = true;
                return error;
            }
        } else if (const Error error = FlushFile(staged); error != Error::None) {
            change.isFlushLost = true;
            return error;
        }
        for (std::string above = GetParent(path); !above.empty(); above = GetParent(above)) folders.insert(GetStaged(above));
    }
    for (const std::string& folder : folders) {
        const Error error = IgnoreMissing(host::FlushFolder(folder.c_str()));
        if (error == Error::None) continue;
        for (auto& [path, change] : m_Changes) change.isFlushLost = change.kind == Kind::File;   // (their names anew too)
        return error;
    }
    return Error::None;
}

/// All that needs room, before anything of the save folder changes
Error SaveJournal::MakeCopies(const Marker& marker) {
    std::set<std::string> folders;
    const auto copy = [&](const std::string& from, const char* pTo, const std::string& path) {
        std::string content;
        Error error = ReadAll(from, &content);
        if (error == Error::None) error = MakeFolders(m_Slot + pTo, GetParent(path));
        const std::string to = m_Slot + pTo + "/" + path;
        if (error == Error::None) error = WriteAll(to, content);
        if (error == Error::None) error = FlushFile(to);
        for (std::string above = GetParent(to); above != m_Slot; above = GetParent(above)) folders.insert(above);
        return error;
    };
    // (those of a try before. What a commit half way has replaced is only in old/)
    if (const Error error = DeleteAny(m_Slot + "/moves"); error != Error::None) return error;
    for (const char* pPart : {"/moves", "/old"}) {
        if (const Error error = MakeIfMissing(m_Slot + pPart); error != Error::None) return error;
    }
    for (const auto& [path, entry] : marker.entries) {
        if (entry.before == entry.after) continue;
        Digest there;   // (moved by a try before: without a copy here, which says so)
        Error error = ReadDigest(GetOwn(path), &there);
        if (error == Error::None && entry.after.kind == Digest::Kind::File && there != entry.after) error = copy(GetStaged(path), "/moves", path);
        if (error == Error::None && entry.before.kind == Digest::Kind::File) {
            const std::string old = m_Slot + "/old/" + path, gone = m_Slot + "/gone/" + path;
            if (error == Error::None && there == entry.before) {
                error = copy(GetOwn(path), "/old", path);
                if (error == Error::None) error = IgnoreMissing(host::RemoveFile(gone.c_str()));   // (the commit has not removed this one)
            } else if (error == Error::None && !host::GetPathKind(gone.c_str())) {
                error = copy(old, "/old", path);
            }
        }
        if (error != Error::None) return error;
    }
    for (const std::string& folder : folders) {
        if (const Error error = host::FlushFolder(folder.c_str()); error != Error::None) return error;
    }
    return Error::None;
}

/// Also in place of the one that is there
Error SaveJournal::WriteMarker(Marker marker, host::File& moves) {
    marker.number = TakeNumber(moves);
    const std::string written = m_Slot + "/commit.new";
    Error error = WriteAll(written, marker.ToText());
    if (error == Error::None) error = FlushFile(written);
    if (error == Error::None) error = host::Rename(written.c_str(), (m_Slot + "/commit").c_str(), Replace::Yes);
    if (error != Error::None) {
        host::RemoveFile(written.c_str());
        return error;
    }
    m_Marker = std::move(marker);
    m_IsMarked = true;
    return Error::None;
}

/// The commit is made for the save folder as it is, which something else changed after a part of it was done. What that wrote is
/// kept elsewhere
Error SaveJournal::Rebase(host::File& moves) {
    constexpr s64 kShownNs = 30000000000;
    std::string kept;
    int number = 1;
    do kept = m_Staging + "/other." + std::to_string(number++);
    while (host::GetPathKind(kept.c_str()));
    Marker marker = m_Marker;
    std::vector<std::string> foreign;
    for (auto& [path, entry] : marker.entries) {
        Digest now;
        if (const Error error = ReadDigest(GetOwn(path), &now); error != Error::None) return error;
        const bool isBetween = now.kind == Digest::Kind::None && std::ranges::find(marker.removals, path) != marker.removals.end();
        if (now == entry.before || now == entry.after || isBetween) continue;
        entry.before = now;
        foreign.push_back(path);
    }
    // (what is new in a folder that goes, or that came anew)
    std::vector<std::string> folders;
    for (const auto& [path, entry] : marker.entries) {
        if (entry.before.kind == Digest::Kind::Folder) folders.push_back(path);
    }
    for (const std::string& path : folders) {
        host::Result<host::Folder> folder = host::Folder::Open(GetOwn(path).c_str());
        for (host::FolderEntry in; folder && folder->Next(&in);) {
            const std::string name = path + "/" + in.name;
            if (marker.entries.contains(name) || std::string_view(in.name).ends_with(kNew)) continue;
            const size_t known = marker.removals.size();
            if (const Error error = AddRemovals(name, &marker); error != Error::None) return error;
            foreign.insert(foreign.end(), marker.removals.begin() + static_cast<std::ptrdiff_t>(known), marker.removals.end());
        }
        if (folder && folder->GetError() != Error::None) return folder->GetError();
    }
    // (what is in the way, a folder after what is in it: "a/b" is after "a")
    marker.removals.clear();
    for (auto one = marker.entries.rbegin(); one != marker.entries.rend(); ++one) {
        if (one->second.before.kind != Digest::Kind::None && one->second.before.kind != one->second.after.kind) marker.removals.push_back(one->first);
    }
    for (const std::string& path : foreign) {
        const Digest::Kind kind = marker.entries.at(path).before.kind;
        std::string content;
        Error error = MakeFolders(m_Staging, kept.substr(m_Staging.size() + 1) + "/" + (kind == Digest::Kind::Folder ? path : GetParent(path)));
        if (error == Error::None && kind == Digest::Kind::File && (error = ReadAll(GetOwn(path), &content)) == Error::None) error = WriteAll(kept + "/" + path, content);
        if (error != Error::None) return error;
    }
    if (const Error error = MakeCopies(marker); error != Error::None) return error;
    if (const Error error = WriteMarker(std::move(marker), moves); error != Error::None) return error;
    host::Log("fs: something else changed the save folder %s while the game saved: the game's save counts, the other's files are in %s", m_Folder.c_str(), kept.c_str());
    if (m_IsPlayers) host::SetNotice(("Another program changed the save while the game saved. The game's save counts; the other's files are in " + kept).c_str(), kShownNs);
    return Error::None;
}

/// The rest of a commit that failed half way comes before any other change
Error SaveJournal::FinishMarked() {
    if (!m_IsMarked) return Error::None;
    host::Result<host::File> moves = LockMoves();
    if (!moves) return moves.GetError();
    bool isCurrent;
    if (const Error error = Verify(m_Slot, m_Marker, &isCurrent); error != Error::None) return error;
    if (!isCurrent) {
        if (const Error error = Rebase(*moves); error != Error::None) return error;
    }
    if (const Error error = DoMarker(m_Slot, m_Marker); error != Error::None) return error;
    Clear();
    return Error::None;
}

Error SaveJournal::Commit(bool* pHasOpenFiles) {
    const host::ScopedLock lock(m_Mutex);
    *pHasOpenFiles = m_OpenCount.load(std::memory_order_acquire) != 0;
    if (*pHasOpenFiles) return Error::None;
    if (const Error refused = Begin(); refused != Error::None) return refused;
    return ToRefusal(CommitLocked());
}
Error SaveJournal::CommitLocked() {
    if (!m_Holes.empty()) return m_Holes.begin()->second.error;
    if (m_Changes.empty()) return Error::None;
    if (const Error error = FlushStaged(); error != Error::None) return error;
    host::Result<host::File> moves = LockMoves();
    if (!moves) return moves.GetError();
    if (const Error error = FinishOthers(); error != Error::None) return error;
    Marker marker;
    if (const Error error = MakeMarker(&marker); error != Error::None) return error;
    if (const Error error = MakeCopies(marker); error != Error::None) return error;
    if (const Error error = WriteMarker(std::move(marker), *moves); error != Error::None) return error;
    if (const Error error = DoMarker(m_Slot, m_Marker); error != Error::None) return error;
    Clear();
    return Error::None;
}

}  // namespace nn::fs::detail
