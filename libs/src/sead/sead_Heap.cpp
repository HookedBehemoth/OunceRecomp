// sead's current heap, as the engine's inlined HeapMgr::getCurrentHeap reads it
#include "sead/sead_Heap.h"

#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Thread.h"

namespace sead {

Heap* GetCurrentHeap() {
    const auto* pThread = reinterpret_cast<const gsys::ThreadObject*>(nn::os::GetTlsValue(gsys::s_pThreadRegistry->threadSlot));
    return pThread != nullptr ? pThread->pCurrentHeap : s_pHeapMgr->pUnk08;
}

}  // namespace sead
