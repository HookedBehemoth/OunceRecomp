#include "host/host_Thread.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace host {

constinit thread_local uint32_t detail::t_ThreadId = 0;

namespace {
constinit std::atomic<ThreadStartListener> s_StartListener{nullptr};
}  // namespace

void SetThreadStartListener(ThreadStartListener listener) { s_StartListener.store(listener, std::memory_order_seq_cst); }

void Thread::Run() {
    if (const ThreadStartListener listener = s_StartListener.load(std::memory_order_seq_cst)) listener(m_Name);
    m_Entry(m_pArgument);
}

void Thread::Retain() { m_References.fetch_add(1, std::memory_order_seq_cst); }

void Thread::Release() {
    if (m_References.fetch_sub(1, std::memory_order_seq_cst) == 1) Destroy();
}

uint32_t Thread::GetId() {
    uint32_t id;
    while ((id = m_Id.load(std::memory_order_seq_cst)) == 0 && !m_Ended.TryWait()) Yield();
    return id;
}

size_t GetGroupNameLength(const char* pName) {
    size_t length = std::strlen(pName);
    while (length != 0 && std::strchr("0123456789 _-", pName[length - 1])) --length;
    return length;
}

namespace {

/// What the threads that ended had used, by name; the last entry is for all names that found no place
struct EndedThreads {
    struct Group {
        char name[64];
        int64_t cpuNs, readyNs;
    };
    static constexpr int kCapacity = 64;

    Mutex mutex;
    Group groups[kCapacity]{};
    int count = 0;
};
constinit EndedThreads s_Ended;

}  // namespace

void Thread::NoteEnd(const char* pName, int64_t cpuNs, int64_t readyNs) {
    constexpr int kLast = EndedThreads::kCapacity - 1;
    char name[sizeof(EndedThreads::Group::name)];
    std::snprintf(name, sizeof(name), "%.*s", static_cast<int>(GetGroupNameLength(pName)), pName);
    const ScopedLock lock(s_Ended.mutex);
    int i = 0;
    while (i < kLast && i < s_Ended.count && std::strcmp(s_Ended.groups[i].name, name) != 0) ++i;
    EndedThreads::Group& group = s_Ended.groups[i];
    if (i == s_Ended.count) {
        std::snprintf(group.name, sizeof(group.name), "%s", i == kLast ? "others" : name);
        ++s_Ended.count;
    }
    group.cpuNs += cpuNs;
    group.readyNs = readyNs < 0 ? -1 : group.readyNs + readyNs;
}

int VisitEndedThreads(void (*visit)(void* pContext, const ThreadUse& use), void* pContext) {
    const ScopedLock lock(s_Ended.mutex);
    for (int i = 0; i < s_Ended.count; ++i) visit(pContext, {0, s_Ended.groups[i].name, s_Ended.groups[i].cpuNs, s_Ended.groups[i].readyNs});
    return s_Ended.count;
}

}  // namespace host
