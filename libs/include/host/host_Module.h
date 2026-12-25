#pragma once

#include <cstddef>
#include <cstdint>

namespace host {

/// A shared library, loaded for the process's life
class Library {
public:
    /// A path, or a bare name that the loader searches. Null: not found
    static Library* Open(const char* pPath);
    void* FindSymbol(const char* pName);

    Library() = delete;
};

/// The executable's full path: its length, 0 on failure
int GetExecutablePath(char* pOut, size_t capacity);
uintptr_t GetExecutableBase();
/// The base of the module that holds the address, 0 for none, and its path when pOut is given
uintptr_t FindModule(const void* pAddress, char* pOut, size_t capacity);
/// The calling thread's return addresses, innermost first: how many
int CaptureBacktrace(void** pOut, int capacity);

}  // namespace host
