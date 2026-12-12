#include "nn/mem/mem_NumberLineAllocator.h"

namespace nn::mem {

// mem_number_line_allocator_get_total_free_size
s32 NumberLineAllocator::GetTotalFreeSize() const {
    const bool locks = m_IsThreadSafe == 1;
    if (locks) nn::os::LockMutex(&m_Mutex);
    // (the sizes summed in 32 bits, as the game adds them)
    u32 total = 0;
    u32 list = 0;
    for (;;) {
        const Range* pHead = &m_pState->lists[list].head;
        for (const Range* pRange = pHead->pNext; pRange != pHead; pRange = pRange->pNext) {
            total += static_cast<u32>(pRange->end) - static_cast<u32>(pRange->begin);
        }
        if (list == LastList) break;
        list = m_pState->nextList[list];
    }
    if (locks) nn::os::UnlockMutex(&m_Mutex);
    return static_cast<s32>(total);
}

}  // namespace nn::mem
