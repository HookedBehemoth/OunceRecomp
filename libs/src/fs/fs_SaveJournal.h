#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "host/host_File.h"
#include "host/host_Mutex.h"
#include "nn/types.h"

namespace nn::fs::detail {

/// A save folder as the console keeps one: what the game changes counts from its Commit on, all of it or nothing, whenever the
/// process or the PC ends. Until then the changes are in a staging folder beside the save folder, and the running game sees them.
///
/// <folder>.staging/<n>/ is one process's, which holds a lock on its `lock` as long as it runs:
/// - files/<path>: the files as they will be
/// - moves/<path>: a copy of each for the commit, which moves it to its place; old/<path>: one of what it replaces or removes. Made
///   before `commit`, so that there is room for all of it, and the save folder can be made whole the one or the other
/// - gone/<path>: the one of old/, from before the commit removes the file. With a file missing in moves/ it tells what the commit has
///   done from what something else has
/// - `commit`: what is to be done, complete and on the disk once the file has this name. It says of each path what was there and
///   what will be, so it can be done again from its start, and a save folder that something else changed since is seen
///
/// Recover does what is left of a commit and drops what was never committed. A commit whose save folder is neither as it was nor
/// as it will be is not done at a start: <folder>.staging/superseded.<k>/ keeps it. While the game runs its state is the newest: the
/// commit is done, and <folder>.staging/other.<k>/ keeps what something else had written. `moves.lock` is held by who moves files; it holds the
/// number of the last commit.
class SaveJournal {
public:
    /// The folder is there, its path without links; the staging folder's name says ".staging" after the save folder's. isPlayers: the
    /// player's save, not the temporary storage
    SaveJournal(std::string folder, std::string staging, bool isPlayers) : m_Folder(std::move(folder)), m_Staging(std::move(staging)), m_IsPlayers(isPlayers) {}
    /// Drops what was not committed
    ~SaveJournal();
    SaveJournal(const SaveJournal&) = delete;
    SaveJournal& operator=(const SaveJournal&) = delete;

    /// The commits that ended processes left. An error, NotFound too: the save folder may be half way between two saves
    host::Error Recover();
    /// This process's place for changes; made by the first change if not before
    host::Error Open();
    /// What the last error of Recover and Open was about, a sentence
    std::string GetProblem();

    const std::string& GetFolder() const { return m_Folder; }
    const std::string& GetStagingFolder() const { return m_Staging; }
    bool IsPlayers() const { return m_IsPlayers; }
    /// There is a last save, and no part of a new one in it
    bool HasWholeSave();

    // A path is relative to the folder, "a/b"

    /// What the running game has there, and the file or folder of the PC that holds it. `*pError`: why there is nothing
    host::PathKind::Type Find(std::string_view path, std::string* pOut, host::Error* pError);
    using Visitor = std::function<void(const char* pName, bool isFolder, u64 size)>;
    /// NotFound: there is no such folder
    host::Error List(std::string_view path, const Visitor& visit);

    host::Error CreateFile(std::string_view path, u64 size);
    /// The file to write to: the staged one, which begins with the first `keptSize` bytes of the old one when it is made here
    host::Result<host::File> ChangeFile(std::string_view path, u64 keptSize);
    host::Error DeleteFile(std::string_view path);
    host::Error RenameFile(std::string_view path, std::string_view newPath);
    host::Error MakeFolder(std::string_view path);
    /// The folder and all in it
    host::Error DeleteFolder(std::string_view path);

    // What was done to a file of ChangeFile's. One that a write failed for blocks the commit until that part is written, or cut off
    void NoteWrite(std::string_view path, u64 offset, u64 size, host::Error error);
    void NoteResize(std::string_view path, u64 size, host::Error error);
    /// Linux tells of a failed flush once, and the next one succeeds without the data: the commit writes the file anew
    void NoteFailedFlush(std::string_view path);

    /// The files that are open for writing: the SDK refuses a commit then
    void AddOpenFiles(int count);
    /// All changes since the last one. `*pHasOpenFiles`: refused for them. After an error it is to be called again: the old files
    /// are whole, or the rest is still to be moved
    host::Error Commit(bool* pHasOpenFiles);

    /// How often the PC refused a change since the last commit that succeeded, with this one
    int CountRefusal() { return m_RefusalCount.fetch_add(1, std::memory_order_acq_rel) + 1; }
    /// That, and from 0 again
    int TakeRefusals() { return m_RefusalCount.exchange(0, std::memory_order_acq_rel); }
    /// When something last changed that is not committed; 0: nothing is waiting
    s64 GetChangedNs() const { return m_ChangedNs.load(std::memory_order_acquire); }

private:
    enum class Kind : u8 { File, Folder, Removed };
    struct Change {
        Kind kind;
        bool isReplacing;            ///< the folder's own entry of the name goes first, with all below it
        bool isFlushLost = false;    ///< to be written anew before the commit
    };
    using Changes = std::map<std::string, Change, std::less<>>;
    /// A part of a file that was not written
    struct Hole {
        host::Error error;
        u64 start, end;
        bool isOfSize = false;   ///< a resize failed: until one succeeds
    };

    /// What is at a path
    struct Digest {
        enum class Kind : u8 { None, File, Folder, Link };   ///< (a link to a folder; one to a file is the file)
        Kind kind = Kind::None;
        u64 size = 0, hash = 0;

        bool operator==(const Digest&) const = default;
    };
    struct Marker {
        struct Entry {
            std::string path;
            Digest before, after;
        };
        u64 number = 0;
        std::vector<std::string> removals;   ///< in this order: a folder after what is in it. Each is an entry too
        std::map<std::string, Entry> entries;

        std::string ToText() const;
        /// False: it is damaged
        bool Parse(const std::string& text);
    };

    /// What is at a path of the PC's in the save folder. An error besides NotFound: it cannot be told now
    host::PathKind Look(const std::string& own, host::Error* pError) const;
    host::Error ReadDigest(const std::string& path, Digest* pOut) const;

    // With the lock of the moves held
    host::Error FinishOthers();
    host::Error DoMarker(const std::string& slot, const Marker& marker);
    host::Error Verify(const std::string& slot, const Marker& marker, bool* pIsCurrent);
    /// marker: null when it is damaged
    host::Error SetAside(const std::string& slot, const Marker* pMarker, const char* pWhy);
    host::Error PutBack(const std::string& slot, const Marker& marker);
    host::Error DropUncommitted(const std::string& slot);
    host::Result<host::File> LockMoves();
    host::Error LockElsewhere();
    u64 TakeNumber(host::File& moves);

    host::Error OpenLocked();
    bool IsStagingLost() const;
    host::Error Begin();
    host::Error FinishMarked();
    host::Error CommitLocked();
    host::Error FlushStaged();
    host::Error MakeMarker(Marker* pOut);
    host::Error MakeCopies(const Marker& marker);
    host::Error WriteMarker(Marker marker, host::File& moves);
    host::Error Rebase(host::File& moves);
    host::Error AddRemovals(const std::string& path, Marker* pOut);
    host::Error Fail(host::Error error, std::string problem);

    std::string GetStaged(std::string_view path) const { return m_Slot + "/files/" + std::string(path); }
    std::string GetOwn(std::string_view path) const { return path.empty() ? m_Folder : m_Folder + "/" + std::string(path); }
    bool IsHidden(std::string_view path) const;
    host::PathKind::Type FindLocked(std::string_view path, std::string* pOut, host::Error* pError);
    host::Error Stage(std::string_view path);
    void Mark(std::string_view path, Kind kind);
    void Touch();
    void Clear();

    const std::string m_Folder, m_Staging;
    const bool m_IsPlayers;
    host::Mutex m_Mutex;   ///< all below
    std::string m_Slot;    ///< <staging>/<n>; empty: not open
    std::string m_Problem;
    host::File m_Lock, m_OtherLock;
    Changes m_Changes;
    std::map<std::string, Hole, std::less<>> m_Holes;
    Marker m_Marker;
    bool m_IsMarked = false;   ///< m_Marker is on the disk: only what it says is left to do
    std::atomic<int> m_OpenCount{0}, m_RefusalCount{0};
    std::atomic<s64> m_ChangedNs{0};
};

}  // namespace nn::fs::detail
