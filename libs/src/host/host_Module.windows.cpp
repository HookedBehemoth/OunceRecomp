#include "host/host_Module.h"

#include <cwchar>

#include "host_Windows.h"

namespace host {

namespace {

/// A module's path (null: the executable's): its length, 0 on failure
int CopyModulePath(HMODULE module, char* pOut, size_t capacity) {
    wchar_t path[kPathMax];
    const DWORD length = GetModuleFileNameW(module, path, static_cast<DWORD>(kPathMax));
    return length != 0 && length < kPathMax ? ToNarrow(path, pOut, capacity) : 0;
}

}  // namespace

Library* Library::Open(const char* pPath) {
    if (!pPath) return nullptr;
    WidePath path(pPath);
    if (!path.isValid) return nullptr;
    for (wchar_t* p = path.text; *p; ++p) {
        if (*p == L'/') *p = L'\\';   // (LoadLibrary takes '\' only)
    }
    // (a path: its own folder is searched for the libraries it needs, as on Linux with $ORIGIN)
    const bool hasFolder = std::wcschr(path.text, L'\\') != nullptr;
    return reinterpret_cast<Library*>(LoadLibraryExW(path.text, nullptr, hasFolder ? LOAD_WITH_ALTERED_SEARCH_PATH : 0));
}

void* Library::FindSymbol(const char* pName) { return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(this), pName)); }

int GetExecutablePath(char* pOut, size_t capacity) {
    if (capacity == 0) return 0;
    pOut[0] = 0;
    return CopyModulePath(nullptr, pOut, capacity);
}

uintptr_t GetExecutableBase() { return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)); }

uintptr_t FindModule(const void* pAddress, char* pOut, size_t capacity) {
    if (capacity != 0) pOut[0] = 0;
    HMODULE module = nullptr;
    constexpr DWORD kFlags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    if (!GetModuleHandleExW(kFlags, static_cast<LPCWSTR>(pAddress), &module) || !module) return 0;
    if (capacity != 0) CopyModulePath(module, pOut, capacity);
    return reinterpret_cast<uintptr_t>(module);
}

int CaptureBacktrace(void** pOut, int capacity) {
    return capacity > 0 ? static_cast<int>(RtlCaptureStackBackTrace(0, static_cast<DWORD>(capacity), pOut, nullptr)) : 0;
}

}  // namespace host
