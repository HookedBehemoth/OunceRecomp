// The crash report of a process whose locks are taken: it ends the process all the same, and says what the crash was
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

#include "host/host_Clock.h"
#include "host/host_Crash.h"
#include "host/host_Log.h"
#include "host/host_Module.h"
#include "host/host_Thread.h"

using namespace host;

namespace {

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

constexpr int64_t kDeadlineNs = 500000000, kLongNs = 20000000000;
const char* g_pLibrary;

struct Case {
    const char* pName;
    void (*hold)(void*);   ///< on another thread: takes a lock for good
    bool isFatal;
    int exitCode;   ///< -1: ended by the fault's signal
    const char* pSays;
};

void HoldNothing(void*) {}
void HoldStderr(void*) {
    flockfile(stderr);
    for (;;) SleepNs(kLongNs);
}
void HoldLoader(void*) { Library::Open(g_pLibrary); }

/// The child: its stderr is the pipe
[[noreturn]] void Crash(const Case& test) {
    InstallCrashReport(kDeadlineNs);
    ThreadRef::Start(test.hold, nullptr, 0, "holder");
    SleepNs(200000000);   // (until the lock is taken)
    if (test.isFatal) Fatal("on purpose");
    *reinterpret_cast<volatile int*>(uintptr_t{0x18}) = 1;
    _exit(0);
}

void Run(const Case& test) {
    int ends[2];
    CHECK(pipe(ends) == 0);
    std::fflush(nullptr);
    const int64_t start = NowNs();
    const pid_t child = fork();
    CHECK(child >= 0);
    if (child == 0) {
        dup2(ends[1], STDERR_FILENO);
        close(ends[0]), close(ends[1]);
        alarm(static_cast<unsigned>(kLongNs / 1000000000));   // (a hang fails the test)
        Crash(test);
    }
    close(ends[1]);
    std::string said;
    char part[512];
    for (ssize_t count; (count = read(ends[0], part, sizeof(part))) > 0 || (count < 0 && errno == EINTR);) said.append(part, static_cast<size_t>(count > 0 ? count : 0));
    close(ends[0]);
    int status = 0;
    CHECK(waitpid(child, &status, 0) == child);
    const bool isAsExpected = test.exitCode < 0 ? WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV : WIFEXITED(status) && WEXITSTATUS(status) == test.exitCode;
    std::printf("%s: status %#x after %.2f s\n", test.pName, static_cast<unsigned>(status), static_cast<double>(NowNs() - start) / 1e9);
    if (!isAsExpected || said.find(test.pSays) == std::string::npos) {
        std::fprintf(stderr, "%s", said.c_str());
        CHECK(!"it ended as expected and said so");
    }
}

}  // namespace

int main(int count, char** ppArguments) {
    CHECK(count == 2);
    g_pLibrary = ppArguments[1];
    constexpr const char* kCut = "CRASH: access violation (write 0x18) at 0x";
    for (const Case& test : {Case{"no lock", HoldNothing, false, -1, "CRASH: end of the report"}, Case{"stderr's lock", HoldStderr, false, 3, kCut},
                             Case{"the loader's lock", HoldLoader, false, 3, kCut}, Case{"a fatal error, stderr's lock", HoldStderr, true, 3, "CRASH: on purpose at 0"}}) {
        Run(test);
    }
    return 0;
}
