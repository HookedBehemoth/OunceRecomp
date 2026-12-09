// sead's current heap, as the engine's inlined HeapMgr::getCurrentHeap reads it
#include "sead/sead_Heap.h"

#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Thread.h"

namespace sead {

Heap* GetCurrentHeap() {
    const auto* pThread = reinterpret_cast<const gsys::ThreadObject*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot));
    return pThread != nullptr ? pThread->pCurrentHeap : s_pHeapMgr->pUnk08;
}

namespace {

/// The thread's current heap replaced (HeapMgr::setCurrentHeap_: the thread is a sead one); the one it had
Heap* SetCurrentHeap(Heap* pHeap) {
    auto* pThread = reinterpret_cast<gsys::ThreadObject*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot));
    Heap* pPrevious = pThread->pCurrentHeap;
    pThread->pCurrentHeap = pHeap;
    return pPrevious;
}

}  // namespace

ScopedCurrentHeapSetter::ScopedCurrentHeapSetter(Heap* pHeap) {
    if (pHeap == nullptr) return;
    m_pPrevious = SetCurrentHeap(pHeap);
    m_IsSet = true;
}

ScopedCurrentHeapSetter::~ScopedCurrentHeapSetter() {
    if (m_IsSet) SetCurrentHeap(m_pPrevious);
}

}  // namespace sead
