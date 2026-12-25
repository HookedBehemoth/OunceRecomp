#include "host/host_Process.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <poll.h>
#include <sys/personality.h>
#include <sys/stat.h>
#include <unistd.h>

namespace host {

uint32_t GetProcessId() { return static_cast<uint32_t>(getpid()); }

void AbandonProcess(int code) {
    std::fflush(nullptr);
    _exit(code);
}

void EndProcessNow(int code, const char* pText) {
    pollfd error{STDERR_FILENO, POLLOUT, 0};   // (a pipe that nobody reads would hold it)
    if (poll(&error, 1, 0) == 1 && (error.revents & POLLOUT) != 0) (void)!write(STDERR_FILENO, pText, std::strlen(pText));
    _exit(code);
}

char** GetArguments(int* /*pCount*/, char** ppArguments) { return ppArguments; }

bool DisableAddressRandomization(char** ppArguments) {
    const int before = personality(0xffffffff);
    if (before < 0) return false;
    if ((before & ADDR_NO_RANDOMIZE) != 0) return true;
    if (personality(static_cast<unsigned long>(before) | ADDR_NO_RANDOMIZE) < 0) return false;
    execv("/proc/self/exe", ppArguments);
    personality(static_cast<unsigned long>(before));   // (not executed again: as it was)
    return false;
}

bool GetTemporaryFolder(char* pOut, size_t capacity) {
    const char* pFolder = std::getenv("XDG_RUNTIME_DIR");
    return std::snprintf(pOut, capacity, "%s", pFolder && pFolder[0] == '/' ? pFolder : "/tmp") < static_cast<int>(capacity);
}

int GetDataHome(char* pOut, size_t capacity) {
    if (capacity == 0) return 0;
    pOut[0] = 0;
    const char *pData = std::getenv("XDG_DATA_HOME"), *pHome = std::getenv("HOME");
    if (pData && pData[0] == '/') {
        std::snprintf(pOut, capacity, "%s", pData);
    } else if (pHome && pHome[0] == '/') {
        char path[PATH_MAX];
        std::snprintf(path, sizeof(path), "%s/.local", pHome);
        mkdir(path, 0755);
        std::snprintf(pOut, capacity, "%s/.local/share", pHome);
    } else {
        return 0;
    }
    mkdir(pOut, 0755);
    return static_cast<int>(std::strlen(pOut));
}

bool IsStderrShown() {
    struct stat status;
    if (fstat(STDERR_FILENO, &status) != 0) return false;
    if (S_ISREG(status.st_mode) || S_ISFIFO(status.st_mode)) return true;
    // (a terminal is; /dev/null and the journal's socket, where a desktop launcher sends it, are not)
    return S_ISCHR(status.st_mode) && isatty(STDERR_FILENO) != 0;
}

}  // namespace host
