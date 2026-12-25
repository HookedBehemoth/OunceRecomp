#include "host/host_Module.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <execinfo.h>
#include <unistd.h>

namespace host {

Library* Library::Open(const char* pPath) {
    return pPath ? static_cast<Library*>(dlopen(pPath, RTLD_NOW | RTLD_LOCAL)) : nullptr;
}

void* Library::FindSymbol(const char* pName) { return dlsym(this, pName); }

int GetExecutablePath(char* pOut, size_t capacity) {
    if (capacity == 0) return 0;
    const ssize_t length = readlink("/proc/self/exe", pOut, capacity - 1);
    pOut[length > 0 ? length : 0] = 0;
    return length > 0 ? static_cast<int>(length) : 0;
}

uintptr_t GetExecutableBase() {
    Dl_info info;
    return dladdr(reinterpret_cast<void*>(&GetExecutableBase), &info) != 0 ? reinterpret_cast<uintptr_t>(info.dli_fbase) : 0;
}

uintptr_t FindModule(const void* pAddress, char* pOut, size_t capacity) {
    Dl_info info;
    if (capacity != 0) pOut[0] = 0;
    if (dladdr(pAddress, &info) == 0 || !info.dli_fbase) return 0;
    const uintptr_t base = reinterpret_cast<uintptr_t>(info.dli_fbase);
    if (capacity != 0) {
        // (the executable's name here is how it was started, maybe a bare name)
        if (base == GetExecutableBase() || !info.dli_fname || !std::strchr(info.dli_fname, '/')) {
            GetExecutablePath(pOut, capacity);
        } else {
            char path[PATH_MAX];
            std::snprintf(pOut, capacity, "%s", realpath(info.dli_fname, path) ? path : info.dli_fname);
        }
    }
    return base;
}

int CaptureBacktrace(void** pOut, int capacity) { return capacity > 0 ? backtrace(pOut, capacity) : 0; }

}  // namespace host
