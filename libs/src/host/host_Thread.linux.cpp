#include "host/host_Thread.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <new>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "host_SignalStack.h"

namespace host {

namespace {

constinit thread_local Thread* t_pSelf = nullptr;

pthread_t ToPthread(uintptr_t handle) { return static_cast<pthread_t>(handle); }

/// The kernel keeps 15 characters of a name
void SetKernelName(pthread_t thread, const char* pName) {
    char shortName[16];
    std::snprintf(shortName, sizeof(shortName), "%s", pName);
    pthread_setname_np(thread, shortName);
}

int64_t ClockNs(clockid_t clock) {
    timespec time;
    clock_gettime(clock, &time);
    return static_cast<int64_t>(time.tv_sec) * 1000000000LL + time.tv_nsec;
}

uint64_t ToMask(const cpu_set_t& set) {
    uint64_t mask = 0;
    for (int i = 0; i < 64; ++i) {
        if (CPU_ISSET(i, &set)) mask |= uint64_t{1} << i;
    }
    return mask;
}

}  // namespace

uint32_t detail::ReadThreadId() { return t_ThreadId = static_cast<uint32_t>(syscall(SYS_gettid)); }

int64_t CurrentThreadCpuNs() { return ClockNs(CLOCK_THREAD_CPUTIME_ID); }

bool IsThreadAsleep(uint32_t id, uint64_t* pSleeps) {
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/self/task/%u/status", id);
    FILE* pFile = std::fopen(path, "r");
    if (pFile == nullptr) return true;   // (ended)
    char line[256];
    char state = 0;
    unsigned long long sleeps = 0;
    while (std::fgets(line, sizeof(line), pFile) != nullptr) {
        std::sscanf(line, "State: %c", &state);
        std::sscanf(line, "voluntary_ctxt_switches: %llu", &sleeps);
    }
    std::fclose(pFile);
    *pSleeps = sleeps;
    return state == 'S';
}

bool CanSeeThreadsSleep() { return true; }

bool IsThreadNapping(uint32_t id) {
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/self/task/%u/syscall", id);
    FILE* pFile = std::fopen(path, "r");
    if (pFile == nullptr) return false;
    long call = -1;
    const bool isInCall = std::fscanf(pFile, "%ld", &call) == 1;   // ("running" otherwise)
    std::fclose(pFile);
    return isInCall && (call == SYS_clock_nanosleep || call == SYS_nanosleep);
}

struct ThreadStart {
    static void* Main(void* pArgument) {
        Thread& self = *static_cast<Thread*>(pArgument);
        t_pSelf = &self;
        self.m_Id.store(CurrentThreadId(), std::memory_order_seq_cst);
        if (self.m_Name[0] != 0) SetKernelName(pthread_self(), self.m_Name);
        void* pStack = InstallSignalStack();
        self.Run();
        RemoveSignalStack(pStack);
        Thread::Finish();
        return nullptr;
    }
};

ThreadRef ThreadRef::Start(Thread::Entry entry, void* pArgument, size_t stackSize, const char* pName) {
    Thread* pThread = new (std::nothrow) Thread;
    if (!pThread) return {};
    pThread->m_Entry = entry;
    pThread->m_pArgument = pArgument;
    pThread->m_References.store(2, std::memory_order_relaxed);   // (the caller's and the thread's own)
    if (pName) std::snprintf(pThread->m_Name, sizeof(pThread->m_Name), "%s", pName);

    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, stackSize != 0 ? (stackSize + 0xffff) & ~size_t{0xffff} : size_t{8} << 20);
    // (into the Thread itself, before the new thread runs, which may use it)
    static_assert(sizeof(pthread_t) == sizeof(pThread->m_Handle));
    const int error = pthread_create(reinterpret_cast<pthread_t*>(&pThread->m_Handle), &attributes, ThreadStart::Main, pThread);
    pthread_attr_destroy(&attributes);
    if (error != 0) {
        delete pThread;
        return {};
    }
    return ThreadRef(pThread);
}

Thread& Thread::Current() {
    if (!t_pSelf) {   // (not started here: the main thread, a library's)
        InstallSignalStack();   // (kept for the thread's life)
        Thread* pThread = new Thread;
        pThread->m_Handle = static_cast<uintptr_t>(pthread_self());
        pThread->m_Id.store(CurrentThreadId(), std::memory_order_relaxed);
        pThread->m_References.store(1, std::memory_order_relaxed);   // (never given back: it outlives the thread)
        t_pSelf = pThread;
    }
    return *t_pSelf;
}

void Thread::Finish() {
    Thread* pSelf = std::exchange(t_pSelf, nullptr);
    if (!pSelf) return;
    pSelf->m_Ended.Set();
    pSelf->Release();
}

void Thread::Exit() {
    Finish();
    pthread_exit(nullptr);
}

// A thread started here is joinable, so its descriptor and stack stay until the last reference goes: a detached one's
// could be unmapped while a reference still names it (SetAffinity, SetName)
void Thread::Destroy() {
    if (m_Entry) {
        const pthread_t thread = ToPthread(m_Handle);
        if (pthread_equal(thread, pthread_self())) {
            pthread_detach(thread);
        } else {
            pthread_join(thread, nullptr);
        }
    }
    delete this;
}

void Thread::SetName(const char* pName) {
    std::snprintf(m_Name, sizeof(m_Name), "%s", pName);
    if (GetId() != 0 && !m_Ended.TryWait()) SetKernelName(ToPthread(m_Handle), pName);
}

void Thread::CopyName(char* pOut, size_t capacity) const {
    if (capacity == 0) return;
    std::snprintf(pOut, capacity, "%s", m_Name);
    // (not started here: the name the kernel has)
    if (m_Name[0] == 0 && capacity >= 16) pthread_getname_np(ToPthread(m_Handle), pOut, capacity);
}

// (nice values. Normal and above are 0: an unprivileged process cannot go below it, and taking a lowering back needs
// RLIMIT_NICE or CAP_SYS_NICE)
bool Thread::SetPriority(ThreadPriority priority) {
    const int nice = priority <= ThreadPriority::Idle     ? 19
                     : priority == ThreadPriority::Lowest ? 10
                     : priority == ThreadPriority::Below  ? 5
                                                          : 0;
    const uint32_t id = GetId();
    if (id == 0 || setpriority(PRIO_PROCESS, static_cast<id_t>(id), nice) != 0) return false;
    m_Priority = priority;
    return true;
}

uint64_t Thread::SetAffinity(uint64_t mask) {
    if (mask == 0) return 0;
    cpu_set_t before, wanted;
    CPU_ZERO(&before);
    pthread_getaffinity_np(ToPthread(m_Handle), sizeof(before), &before);
    CPU_ZERO(&wanted);
    for (int i = 0; i < 64; ++i) {
        if ((mask >> i & 1) != 0) CPU_SET(i, &wanted);
    }
    if (pthread_setaffinity_np(ToPthread(m_Handle), sizeof(wanted), &wanted) != 0) return 0;
    const uint64_t old = ToMask(before);
    return old != 0 ? old : 1;
}

int VisitThreads(void (*visit)(void* pContext, const ThreadUse& use), void* pContext) {
    DIR* pTasks = opendir("/proc/self/task");
    if (!pTasks) return 0;
    const double nsPerTick = 1e9 / static_cast<double>(sysconf(_SC_CLK_TCK));
    int count = 0;
    while (const dirent* pEntry = readdir(pTasks)) {
        const int id = std::atoi(pEntry->d_name);
        if (id <= 0) continue;
        char path[64], line[512];
        std::snprintf(path, sizeof(path), "/proc/self/task/%d/stat", id);
        FILE* pFile = std::fopen(path, "r");
        if (!pFile) continue;   // (it has ended)
        line[std::fread(line, 1, sizeof(line) - 1, pFile)] = 0;
        std::fclose(pFile);
        const char* pOpen = std::strchr(line, '(');
        char* pClose = std::strrchr(line, ')');
        unsigned long long user = 0, system = 0;   // (fields 14 and 15, after the state at field 3)
        if (!pOpen || !pClose ||
            std::sscanf(pClose + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &user, &system) != 2) {
            continue;
        }
        *pClose = 0;
        visit(pContext, {static_cast<uint32_t>(id), pOpen + 1, static_cast<int64_t>(static_cast<double>(user + system) * nsPerTick)});
        ++count;
    }
    closedir(pTasks);
    return count;
}

int GetProcessorCount() { return static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN)); }

namespace {

/// The process's mask as it started, taken before main: Linux keeps no process mask apart from its threads', and one read
/// later from a thread that pinned itself would be that thread's
constinit uint64_t s_ProcessAffinity = 0;

__attribute__((constructor)) void ReadProcessAffinity() {
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) s_ProcessAffinity |= ToMask(set);
}

int ReadNumber(const char* pPath) {
    int value = -1;
    if (FILE* pFile = std::fopen(pPath, "r")) {
        if (std::fscanf(pFile, "%d", &value) != 1) value = -1;
        std::fclose(pFile);
    }
    return value;
}

int ReadTopology(int processor, const char* pName) {
    char path[128];
    std::snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%d/topology/%s", processor, pName);
    return ReadNumber(path);
}

}  // namespace

uint64_t GetProcessAffinity() {
    if (s_ProcessAffinity == 0) ReadProcessAffinity();
    return s_ProcessAffinity;
}

int GetCoreMasks(uint64_t* pMasks, int capacity) {
    struct Core {
        int package;
        int id;
        uint64_t mask;
    };
    Core cores[64];
    int count = 0;
    long processors = sysconf(_SC_NPROCESSORS_CONF);
    if (processors > 64) processors = 64;
    for (int i = 0; i < processors; ++i) {
        int id = ReadTopology(i, "core_id");
        int package = ReadTopology(i, "physical_package_id");
        if (id < 0) {
            id = i;
            package = 0;
        }
        int k = 0;
        while (k < count && (cores[k].package != package || cores[k].id != id)) ++k;
        if (k == count) cores[count++] = {package, id, 0};
        cores[k].mask |= uint64_t{1} << i;
    }
    for (int k = 0; k < count && k < capacity; ++k) pMasks[k] = cores[k].mask;
    return count;
}

}  // namespace host
