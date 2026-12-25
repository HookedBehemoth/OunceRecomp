// (first: windows.h's ExitProcess is a function of the same name, outside the namespace)
#include "host_Windows.h"

#include "host/host_Process.h"

#include <clocale>
#include <cstdio>
#include <cstdlib>
#include <io.h>
#include <shellapi.h>
#include <shlobj.h>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace host {

uint32_t GetProcessId() { return static_cast<uint32_t>(GetCurrentProcessId()); }

// (no DLL detach either: the Vulkan driver's threads would be waited for)
void AbandonProcess(int code) {
    std::fflush(nullptr);
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
    for (;;) {}
}

void EndProcessNow(int code, const char* pText) {
    DWORD written;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), pText, static_cast<DWORD>(std::strlen(pText)), &written, nullptr);
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
    for (;;) {}
}

char** GetArguments(int* pCount, char** ppArguments) {
    std::setlocale(LC_CTYPE, ".UTF8");   // (the C library's narrow file names, fopen's, as UTF-8)
    SetConsoleOutputCP(CP_UTF8);
    int count = 0;
    wchar_t** ppWide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!ppWide) return ppArguments;
    char** ppOut = static_cast<char**>(std::calloc(static_cast<size_t>(count) + 1, sizeof(char*)));   // (for the process's life)
    for (int i = 0; i < count; ++i) {
        const int length = WideCharToMultiByte(CP_UTF8, 0, ppWide[i], -1, nullptr, 0, nullptr, nullptr);
        ppOut[i] = static_cast<char*>(std::calloc(length > 0 ? static_cast<size_t>(length) : 1, 1));
        if (length > 0) WideCharToMultiByte(CP_UTF8, 0, ppWide[i], -1, ppOut[i], length, nullptr, nullptr);
    }
    LocalFree(ppWide);
    *pCount = count;
    return ppOut;
}

bool DisableAddressRandomization(char** /*ppArguments*/) { return false; }

bool GetTemporaryFolder(char* pOut, size_t capacity) {
    wchar_t path[MAX_PATH + 2];
    const DWORD length = GetTempPathW(MAX_PATH + 2, path);
    return length != 0 && length < MAX_PATH + 2 && ToNarrow(path, pOut, capacity) != 0;
}

int GetDataHome(char* pOut, size_t capacity) {
    if (capacity == 0) return 0;
    pOut[0] = 0;
    PWSTR pPath = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &pPath)) || !pPath) return 0;
    const int length = ToNarrow(pPath, pOut, capacity);
    CoTaskMemFree(pPath);
    return length;
}

bool IsStderrShown() {
    const HANDLE handle = reinterpret_cast<HANDLE>(_get_osfhandle(2));
    if (handle == INVALID_HANDLE_VALUE || !handle) return false;
    const DWORD type = GetFileType(handle);
    if (type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE) return true;
    DWORD mode;
    return type == FILE_TYPE_CHAR && GetConsoleMode(handle, &mode);   // (a console is; NUL is a character device too)
}

}  // namespace host
