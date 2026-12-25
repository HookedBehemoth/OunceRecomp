#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "host/host_Error.h"

/// Files and folders. A path is UTF-8, with '/' between its parts.
namespace host {

inline constexpr size_t kPathMax = 4096;

enum class OpenMode : int { Read = 1, Write = 2, Create = 4, Exclusive = 8, Truncate = 16 };
constexpr OpenMode operator|(OpenMode a, OpenMode b) { return static_cast<OpenMode>(static_cast<int>(a) | static_cast<int>(b)); }
constexpr bool Has(OpenMode mode, OpenMode bit) { return (static_cast<int>(mode) & static_cast<int>(bit)) != 0; }

class File {
public:
    /// A folder is refused: Error::Access
    static Result<File> Open(const char* pPath, OpenMode mode);

    File() = default;
    File(File&& other) noexcept : m_Handle(std::exchange(other.m_Handle, kNone)) {}
    File& operator=(File&& other) noexcept {
        std::swap(m_Handle, other.m_Handle);
        return *this;
    }
    ~File();

    /// It is open
    explicit operator bool() const { return m_Handle != kNone; }
    /// How many bytes were read (fewer: the file's end), or an Error below 0
    int64_t ReadAt(std::span<std::byte> buffer, uint64_t offset);
    /// All of them, or an Error below 0
    int64_t WriteAt(std::span<const std::byte> bytes, uint64_t offset);
    /// Its size, or an Error below 0
    int64_t GetSize() const;
    Error Resize(uint64_t size);
    Error Flush();
    /// An exclusive lock, without waiting, until the file closes. NotSupported: the file system has no locks
    enum class Lock : uint8_t { Taken, Held, NotSupported };
    Lock TryLock();
    /// Reads will be scattered: no read-ahead
    void ExpectRandomReads();
    /// The whole file, read-only, for the process's life; it outlives the File. Empty when the file is, or on failure
    std::span<const std::byte> MapForever();

private:
    static constexpr intptr_t kNone = -1;

    explicit File(intptr_t handle) : m_Handle(handle) {}

    intptr_t m_Handle = kNone;   ///< a descriptor; Windows: a HANDLE
};

/// What a path names, its link followed
struct PathKind {
    enum class Type : uint8_t { None, File, Folder };

    Type type = Type::None;
    bool isLink = false;   ///< the path itself is a link; of type None, one to nothing

    explicit operator bool() const { return type != Type::None; }
};
/// None: `*pError` tells whether it is not there (NotFound) or could not be looked at
PathKind GetPathKind(const char* pPath, Error* pError = nullptr);

Error MakeFolder(const char* pPath);
Error RemoveFolder(const char* pPath);
Error RemoveFile(const char* pPath);
enum class Replace : bool { No, Yes };
/// (Windows: a target that is read-only is replaced too, and one that another program holds is waited for, some seconds)
Error Rename(const char* pFrom, const char* pTo, Replace replace);
Error ChangeFolder(const char* pPath);
/// The path without links and "." parts, of something that is there
Error GetRealPath(const char* pPath, char* pOut, size_t capacity);
/// What was made, renamed and removed in the folder outlasts a power cut (Windows: a rename waits for that itself)
Error FlushFolder(const char* pPath);

struct FolderEntry {
    char name[768];   ///< (Windows: 255 characters of UTF-16)
    PathKind kind;
    uint64_t size;
};
class Folder {
public:
    static Result<Folder> Open(const char* pPath);

    Folder() = default;
    Folder(Folder&& other) noexcept : m_pState(std::exchange(other.m_pState, nullptr)), m_Error(other.m_Error) {}
    Folder& operator=(Folder&& other) noexcept {
        std::swap(m_pState, other.m_pState);
        std::swap(m_Error, other.m_Error);
        return *this;
    }
    ~Folder();

    /// The next entry, "." and ".." left out; false at the end, or when the rest could not be read (GetError)
    bool Next(FolderEntry* pOut);
    Error GetError() const { return m_Error; }

private:
    struct State;   // (the system's, host_File.<system>.cpp)

    explicit Folder(State* pState) : m_pState(pState) {}

    State* m_pState = nullptr;
    Error m_Error = Error::None;
};

}  // namespace host
