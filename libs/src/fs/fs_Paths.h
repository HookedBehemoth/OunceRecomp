#pragma once

#include "host/host_File.h"
#include "nn/types.h"

/// The mounts, and what a path of the game's is on the PC
namespace nn::fs::detail {

constexpr u32 kResultPathNotFound = 0x202, kResultPathAlreadyExists = 0x402, kResultNotMounted = 0xCA02, kResultOutOfRange = 0x2EE202;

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
    /// It names a mount, and stays below it: no "." or ".." part, no control character
    bool IsValid() const { return m_pRest != nullptr; }

private:
    char m_Text[0x302];   ///< (the SDK's longest path and its end)
    size_t m_MountLength = 0;
    const char* m_pRest = nullptr;
};

struct Resolved {
    HostPath path;
    bool isWritable = false;
    bool isRom = false;   ///< a mod may have it, or entries of it
};
/// False: no such mount, or the path is not valid. A file of the RomFS that a mod has is the mod's
bool Resolve(const GuestPath& path, Resolved* pOut);
/// The same for what changes files: false too in a mount that is read-only
bool ResolveWritable(const GuestPath& path, Resolved* pOut);

/// Every folder above the path
void MakeParents(const char* pPath);
/// The SDK's result for a change of the game's files. What the PC refuses (a folder that cannot be written, a full disk) has no
/// result of its own there, so the log says it
u32 ToResult(host::Error error, const HostPath& path);
/// log.fs
bool IsLogging();

}  // namespace nn::fs::detail
