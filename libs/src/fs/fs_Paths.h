#pragma once

#include <atomic>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "fs_SaveJournal.h"
#include "host/host_Clock.h"
#include "host/host_File.h"
#include "host/host_Log.h"
#include "host/host_Notice.h"
#include "nn/types.h"

/// The mounts, and what a path of the game's is on the PC
namespace nn::fs::detail {

constexpr u32 kResultPathNotFound = 0x202, kResultPathAlreadyExists = 0x402, kResultDirectoryNotEmpty = 0x1002, kResultNotMounted = 0xCA02,
              kResultNotEnoughSpace = 0x3C02, kResultOutOfRange = 0x2EE202;

/// A path on the PC. Longer than the 260 characters of Windows' MAX_PATH: a game folder may be deep
struct HostPath {
    char text[1024];

    /// "<folder>/<rest>"; false: too long
    bool Set(const char* pFolder, const char* pRest);
};

/// A path of the game's, copied out of its memory once: another thread may change it there between a check and the use.
/// Null, or without an end within a path's length: ""
class GuestPath {
public:
    explicit GuestPath(const char* pPath);

    const char* GetText() const { return m_Text; }
    /// What follows "<mount>:/"
    const char* GetRest() const { return m_pRest; }
    bool HasMount(const char* pName) const;
    /// It names a mount, and stays below it: no "." or ".." part, no control character, no '\'
    bool IsValid() const { return m_pRest != nullptr; }

private:
    char m_Text[0x302];   ///< (the SDK's longest path and its end)
    size_t m_MountLength = 0;
    const char* m_pRest = nullptr;
};

struct Resolved {
    HostPath path;   ///< in the RomFS
    bool isRom = false;   ///< a mod may have it, or entries of it
    std::shared_ptr<SaveJournal> pJournal;   ///< a save folder's: it knows where `rest` is. Null: the mount is read-only
    std::string rest;   ///< "a/b"
};
/// False: no such mount, or the path is not valid. A file of the RomFS that a mod has is the mod's
bool Resolve(const GuestPath& path, Resolved* pOut);

/// The SDK's result for a change of the game's files, `pPath` for the log. What the PC refuses has no result of its own there, so
/// the log says it, once in a row, and the player is told while saves fail. The game has nothing for that (the console reserves a
/// save's room beforehand) and tries again without a pause for ever: such a refusal takes a second, until the program ends
u32 ToResult(host::Error error, const char* pPath, SaveJournal& journal);
/// log.fs
bool IsLogging();

/// Something of a save is read, written or committed now: the program's end waits for it
class SaveWork {
public:
    SaveWork() { s_Count.fetch_add(1, std::memory_order_acq_rel); }
    ~SaveWork() { s_Count.fetch_sub(1, std::memory_order_acq_rel); }
    SaveWork(const SaveWork&) = delete;
    SaveWork& operator=(const SaveWork&) = delete;

    static bool IsGoingOn() { return s_Count.load(std::memory_order_acquire) != 0; }

private:
    static inline constinit std::atomic<int> s_Count{0};
};

/// Reads something of a save. An error that does not say that it is not there must not look like no save, or the game puts a new
/// one in its place: tried again for 10 s, which the player sees, then the program ends. `read` returns a host::Error; NotFound is
/// an answer unless `isMissingAnError`
template <typename F>
host::Error ReadSave(const char* pPath, F&& read, bool isMissingAnError = false) {
    constexpr char kCannotBeRead[] = "The save cannot be read";
    constexpr s64 kMostNs = 10000000000, kQuietNs = 1000000000, kPauseNs = 100000000;
    const s64 start = host::NowNs();
    bool isTold = false, isLogged = false;
    for (;; host::SleepNs(kPauseNs)) {
        const host::Error error = read();
        if (error == host::Error::None || (error == host::Error::NotFound && !isMissingAnError)) {
            if (isTold) host::ClearNotice(kCannotBeRead);
            return error;
        }
        const s64 taken = host::NowNs() - start;
        if (taken > kMostNs) host::Fatal("fs: %s cannot be read (%s). The program ends, so that no new save takes its place", pPath, host::GetErrorText(error));
        if (!std::exchange(isLogged, true)) host::Log("fs: %s cannot be read (%s)", pPath, host::GetErrorText(error));
        if (taken > kQuietNs && !std::exchange(isTold, true)) {
            char text[1200];
            std::snprintf(text, sizeof(text), "%s: %s (%s). Trying again for some seconds, then the game ends.", kCannotBeRead, host::GetErrorText(error), pPath);
            host::SetNotice(text);
        }
    }
}

}  // namespace nn::fs::detail
