#include "host/host_Thread.h"

#include <atomic>
#include <cstdio>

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

}  // namespace host
