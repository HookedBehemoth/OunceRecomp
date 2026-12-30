#include "host/host_Thread.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>

#include "host_SignalStack.h"
#include "host_Windows.h"

#pragma comment(lib, "ntdll.lib")

/// (ntdll) the thread of `process` after `thread`, opened with `access`; the first one after a null handle
extern "C" __declspec(dllimport) long __stdcall NtGetNextThread(HANDLE process, HANDLE thread, ACCESS_MASK access, ULONG attributes,
                                                                ULONG flags, HANDLE* pNext);

namespace host {

namespace {

constinit thread_local Thread* t_pSelf = nullptr;

HANDLE ToHandle(uintptr_t handle) { return reinterpret_cast<HANDLE>(handle); }

int64_t ToNs(FILETIME time) {
    return static_cast<int64_t>((static_cast<uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime) * 100);
}

/// The CPU time a thread has used; below 0 when the system does not say
int64_t GetCpuNs(HANDLE thread) {
    FILETIME created, ended, kernel, user;
    return GetThreadTimes(thread, &created, &ended, &kernel, &user) ? ToNs(kernel) + ToNs(user) : -1;
}

void SetSystemName(HANDLE thread, const char* pName) {
    wchar_t name[64];
    if (ToWide(pName, name, 64)) SetThreadDescription(thread, name);
}

void CopySystemName(HANDLE thread, char* pOut, size_t capacity) {
    PWSTR pName = nullptr;
    if (!SUCCEEDED(GetThreadDescription(thread, &pName)) || !pName) return;
    ToNarrow(pName, pOut, capacity);
    LocalFree(pName);
}

}  // namespace

// (room on the thread's own stack for the fault handlers when it overflows)
void* InstallSignalStack() {
    ULONG size = 64 << 10;
    SetThreadStackGuarantee(&size);
    return nullptr;
}
void RemoveSignalStack(void* /*pStack*/) {}

uint32_t detail::ReadThreadId() { return t_ThreadId = static_cast<uint32_t>(GetCurrentThreadId()); }

int64_t CurrentThreadCpuNs() {
    const int64_t used = GetCpuNs(GetCurrentThread());
    return used < 0 ? 0 : used;
}

struct ThreadStart {
    static DWORD WINAPI Main(LPVOID pArgument) {
        Thread& self = *static_cast<Thread*>(pArgument);
        t_pSelf = &self;
        self.m_Id.store(CurrentThreadId(), std::memory_order_seq_cst);
        InstallSignalStack();
        if (self.m_Name[0] != 0) SetSystemName(GetCurrentThread(), self.m_Name);
        self.Run();
        Thread::Finish();
        return 0;
    }
};

ThreadRef ThreadRef::Start(Thread::Entry entry, void* pArgument, size_t stackSize, const char* pName) {
    Thread* pThread = new (std::nothrow) Thread;
    if (!pThread) return {};
    pThread->m_Entry = entry;
    pThread->m_pArgument = pArgument;
    pThread->m_References.store(2, std::memory_order_relaxed);   // (the caller's and the thread's own)
    if (pName) std::snprintf(pThread->m_Name, sizeof(pThread->m_Name), "%s", pName);
    const size_t size = stackSize != 0 ? (stackSize + 0xffff) & ~size_t{0xffff} : size_t{8} << 20;
    // (suspended until its handle is in the Thread, which the new thread may use)
    const HANDLE handle =
        CreateThread(nullptr, size, ThreadStart::Main, pThread, STACK_SIZE_PARAM_IS_A_RESERVATION | CREATE_SUSPENDED, nullptr);
    if (!handle) {
        delete pThread;
        return {};
    }
    pThread->m_Handle = reinterpret_cast<uintptr_t>(handle);
    ResumeThread(handle);
    return ThreadRef(pThread);
}

Thread& Thread::Current() {
    if (!t_pSelf) {   // (not started here: the main thread, a library's)
        InstallSignalStack();
        Thread* pThread = new Thread;
        HANDLE handle = nullptr;
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &handle, 0, FALSE, DUPLICATE_SAME_ACCESS);
        pThread->m_Handle = reinterpret_cast<uintptr_t>(handle);
        pThread->m_Id.store(CurrentThreadId(), std::memory_order_relaxed);
        pThread->m_References.store(1, std::memory_order_relaxed);   // (never given back: it outlives the thread)
        t_pSelf = pThread;
    }
    return *t_pSelf;
}

void Thread::Finish() {
    Thread* pSelf = std::exchange(t_pSelf, nullptr);
    if (!pSelf) return;
    NoteEnd(pSelf->m_Name, CurrentThreadCpuNs(), -1);
    pSelf->m_Ended.Set();
    pSelf->Release();
}

void Thread::Exit() {
    Finish();
    ExitThread(0);
}

void Thread::Destroy() {
    if (m_Handle != 0) CloseHandle(ToHandle(m_Handle));
    delete this;
}

void Thread::SetName(const char* pName) {
    std::snprintf(m_Name, sizeof(m_Name), "%s", pName);
    if (m_Handle != 0) SetSystemName(ToHandle(m_Handle), pName);
}

void Thread::CopyName(char* pOut, size_t capacity) const {
    if (capacity == 0) return;
    std::snprintf(pOut, capacity, "%s", m_Name);
    if (m_Name[0] == 0 && m_Handle != 0) CopySystemName(ToHandle(m_Handle), pOut, capacity);
}

bool Thread::SetPriority(ThreadPriority priority) {
    constexpr int kPriorities[] = {THREAD_PRIORITY_IDLE,   THREAD_PRIORITY_LOWEST,       THREAD_PRIORITY_BELOW_NORMAL,
                                   THREAD_PRIORITY_NORMAL, THREAD_PRIORITY_ABOVE_NORMAL, THREAD_PRIORITY_HIGHEST};
    const int idle = static_cast<int>(ThreadPriority::Idle), highest = static_cast<int>(ThreadPriority::Highest);
    const int wanted = static_cast<int>(priority);
    const int level = kPriorities[(wanted < idle ? idle : wanted > highest ? highest : wanted) - idle];
    if (m_Handle == 0 || !SetThreadPriority(ToHandle(m_Handle), level)) return false;
    m_Priority = priority;
    return true;
}

uint64_t Thread::SetAffinity(uint64_t mask) {
    if (mask == 0 || m_Handle == 0) return 0;
    return static_cast<uint64_t>(SetThreadAffinityMask(ToHandle(m_Handle), static_cast<DWORD_PTR>(mask)));
}

int VisitThreads(void (*visit)(void* pContext, const ThreadUse& use), void* pContext) {
    // (this process's threads alone: a Toolhelp snapshot holds every thread of the system, 4600 of them on a desktop, and
    // took 40 ms of the Presentation Thread at each report of the frames' CPU time, a frame over 40 ms every 600 presents)
    int count = 0;
    HANDLE thread = nullptr, next = nullptr;
    while (NtGetNextThread(GetCurrentProcess(), thread, THREAD_QUERY_LIMITED_INFORMATION, 0, 0, &next) >= 0) {
        if (thread) CloseHandle(thread);
        thread = next;
        char name[64] = "";
        CopySystemName(thread, name, sizeof(name));
        const int64_t used = GetCpuNs(thread);
        if (used < 0) continue;
        visit(pContext, {static_cast<uint32_t>(GetThreadId(thread)), name, used, -1});
        ++count;
    }
    if (thread) CloseHandle(thread);
    return count;
}

// ---- processors: the first processor group's, as the affinity calls take a group's mask ----

int GetProcessorCount() {
    const DWORD count = GetActiveProcessorCount(0);
    return count != 0 ? static_cast<int>(count) : 1;
}

uint64_t GetProcessAffinity() {
    DWORD_PTR process = 0, system = 0;
    return GetProcessAffinityMask(GetCurrentProcess(), &process, &system) ? static_cast<uint64_t>(process) : 0;
}

int GetCoreMasks(uint64_t* pMasks, int capacity) {
    DWORD size = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &size);
    if (size == 0) return 0;
    const std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[size]);
    const auto at = [&](DWORD offset) { return reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.get() + offset); };
    if (!buffer || !GetLogicalProcessorInformationEx(RelationProcessorCore, at(0), &size)) return 0;
    int count = 0;
    for (DWORD offset = 0; offset < size; offset += at(offset)->Size) {
        const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX& info = *at(offset);
        if (info.Relationship != RelationProcessorCore || info.Processor.GroupMask[0].Group != 0) continue;
        if (count < capacity) pMasks[count] = static_cast<uint64_t>(info.Processor.GroupMask[0].Mask);
        ++count;
    }
    return count;
}

}  // namespace host
