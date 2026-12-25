#pragma once

#include <atomic>
#include <functional>
#include <map>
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
/// - `commit`: what is to be done, complete and on the disk once the file has this name. First the removals; then it is renamed
///   to `moves`, and the new files are moved over the old ones. Either part can be done again from its start
///
/// Open does what is left of a commit and drops what was never committed. `moves.lock` is held by who moves files.
class SaveJournal {
public:
    /// The folder is there. isPlayers: the player's save, not the temporary storage
    SaveJournal(std::string folder, bool isPlayers) : m_Folder(std::move(folder)), m_Staging(m_Folder + ".staging"), m_IsPlayers(isPlayers) {}
    /// Drops what was not committed
    ~SaveJournal();
    SaveJournal(const SaveJournal&) = delete;
    SaveJournal& operator=(const SaveJournal&) = delete;

    /// An error: the staging folder cannot be made, or an unfinished save not be finished
    host::Error Open();
    const std::string& GetFolder() const { return m_Folder; }
    const std::string& GetStagingFolder() const { return m_Staging; }
    bool IsPlayers() const { return m_IsPlayers; }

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

    /// The files that are open for writing: the SDK refuses a commit then
    void AddOpenFiles(int count) { m_OpenCount.fetch_add(count, std::memory_order_acq_rel); }
    bool HasOpenFiles() const { return m_OpenCount.load(std::memory_order_acquire) != 0; }
    /// All changes since the last one. After an error it is to be called again: the old files are whole, or the rest is still to
    /// be moved
    host::Error Commit();

    /// A write to a file of ChangeFile's
    void NoteWrite() { m_ChangedNs.store(GetNow(), std::memory_order_release); }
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
        bool isReplacing;   ///< the folder's own entry of the name goes first, with all below it
    };
    enum class Step : u8 { Removals, Moves };
    using Changes = std::map<std::string, Change, std::less<>>;

    static s64 GetNow();
    static bool Parse(const std::string& path, Changes* pOut);
    static host::Error Apply(const std::string& folder, const std::string& slot, const Changes& changes, Step step);
    static host::Error FinishSlot(const std::string& folder, const std::string& slot);

    host::Error OpenSlot();
    host::Error FinishOthers();
    std::string GetStaged(std::string_view path) const { return m_Slot + "/files/" + std::string(path); }
    std::string GetOwn(std::string_view path) const { return path.empty() ? m_Folder : m_Folder + "/" + std::string(path); }
    bool IsHidden(std::string_view path) const;
    host::PathKind::Type FindLocked(std::string_view path, std::string* pOut, host::Error* pError);
    host::Error Stage(std::string_view path);
    void Mark(std::string_view path, Kind kind);
    host::Error Write();
    host::Error FinishMarked();
    host::Error CommitLocked();
    void Clear();

    const std::string m_Folder, m_Staging;
    const bool m_IsPlayers;
    host::Mutex m_Mutex;   ///< all below
    std::string m_Slot;    ///< <staging>/<n>; empty: not open
    host::File m_Lock;
    Changes m_Changes;
    bool m_IsMarked = false;   ///< the marker is on the disk: only what it says is left to do
    std::atomic<int> m_OpenCount{0}, m_RefusalCount{0};
    std::atomic<s64> m_ChangedNs{0};
};

/// The whole of a folder, a link in it without what it points to: the first error, if something stays
host::Error DeleteTree(const char* pFolder);

}  // namespace nn::fs::detail
