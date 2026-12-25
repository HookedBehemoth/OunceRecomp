#pragma once

// <windows.h> as every file here takes it, and the paths' and names' text
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#undef Yield   // (an empty macro there; host::Yield)

#include <cstddef>

#include "host/host_File.h"

namespace host {

/// UTF-8 as UTF-16. False: it does not fit, or is not UTF-8
bool ToWide(const char* pText, wchar_t* pOut, int capacity);
/// UTF-16 as UTF-8, its '\' as '/': its length, 0 when it does not fit
int ToNarrow(const wchar_t* pText, char* pOut, size_t capacity);

/// A path for a Win32 call. A long one gets the prefix \\?\ , which Windows takes past 260 characters without the system's
/// long-paths setting
struct WidePath {
    explicit WidePath(const char* pPath) : isValid(ToWide(pPath, text, static_cast<int>(kPathMax)) && Lengthen()) {}

    /// False: it does not fit
    bool Lengthen();

    wchar_t text[kPathMax];
    bool isValid;
};

/// A handle that closes itself
class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle) : m_Handle(handle) {}
    ~ScopedHandle() {
        if (*this) CloseHandle(m_Handle);
    }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;

    explicit operator bool() const { return m_Handle && m_Handle != INVALID_HANDLE_VALUE; }
    HANDLE Get() const { return m_Handle; }

private:
    HANDLE m_Handle;
};

}  // namespace host
