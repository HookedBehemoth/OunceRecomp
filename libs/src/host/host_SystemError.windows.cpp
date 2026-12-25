#include "host_SystemError.h"

#include "host_Windows.h"

#include <cwchar>

namespace host {

Error ToError(unsigned long systemError) {
    switch (systemError) {
        case ERROR_SUCCESS: return Error::None;
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_NAME:
        case ERROR_BAD_NETPATH:
        case ERROR_DIRECTORY: return Error::NotFound;
        case ERROR_ALREADY_EXISTS:
        case ERROR_FILE_EXISTS: return Error::Exists;
        case ERROR_ACCESS_DENIED:
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
        case ERROR_WRITE_PROTECT: return Error::Access;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
        case ERROR_COMMITMENT_LIMIT: return Error::NoMemory;
        case ERROR_TIMEOUT:
        case WAIT_TIMEOUT: return Error::TimedOut;
        case ERROR_DIR_NOT_EMPTY: return Error::NotEmpty;
        case ERROR_INVALID_PARAMETER: return Error::Invalid;
        case ERROR_DISK_FULL:
        case ERROR_HANDLE_DISK_FULL:
        case ERROR_DISK_QUOTA_EXCEEDED: return Error::NoSpace;
        default: return Error::Failed;
    }
}

Error GetLastSystemError() { return ToError(GetLastError()); }

bool ToWide(const char* pText, wchar_t* pOut, int capacity) {
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, pText, -1, pOut, capacity) > 0;
}

bool WidePath::Lengthen() {
    constexpr size_t kLong = 240;   // (a folder has to leave room for an 8.3 name below 260)
    if (std::wcslen(text) < kLong || std::wcsncmp(text, L"\\\\?\\", 4) == 0) return true;
    wchar_t full[kPathMax];   // (absolute, with '\' and without "." parts: the prefix turns those rules off)
    const DWORD length = GetFullPathNameW(text, static_cast<DWORD>(kPathMax), full, nullptr);
    if (length == 0 || length >= kPathMax) return false;
    const bool isShare = full[0] == L'\\' && full[1] == L'\\';   // (\\server\share: \\?\UNC\server\share)
    return std::swprintf(text, kPathMax, L"%ls%ls", isShare ? L"\\\\?\\UNC" : L"\\\\?\\", isShare ? full + 1 : full) > 0;
}

int ToNarrow(const wchar_t* pText, char* pOut, size_t capacity) {
    if (capacity == 0) return 0;
    const int size = capacity > 0x7fffffff ? 0x7fffffff : static_cast<int>(capacity);
    const int length = WideCharToMultiByte(CP_UTF8, 0, pText, -1, pOut, size, nullptr, nullptr);
    if (length <= 0) {
        pOut[0] = 0;
        return 0;
    }
    for (char* p = pOut; *p; ++p) {
        if (*p == '\\') *p = '/';
    }
    return length - 1;
}

}  // namespace host
