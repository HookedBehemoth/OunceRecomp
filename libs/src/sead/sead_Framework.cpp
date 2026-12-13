// sead's framework: the main loop (docs/direct/frame-loop.md), the task manager's prepare
#include "sead/sead_Framework.h"

#include "sead/sead_Heap.h"

namespace sead {

void GameFramework::RunLoop() {
    for (;;) ProcFrame();
}

void TaskMgr::PrepareNext() {
    nn::os::LockMutex(&mutex);
    if (prepareHead.next == &prepareHead) {
        nn::os::UnlockMutex(&mutex);
        return;
    }
    TaskBase* const pTask = static_cast<TaskNode*>(prepareHead.next)->pTask;
    nn::os::UnlockMutex(&mutex);
    if (pTask == nullptr) return;

    // (its primary heap current for the prepare and what follows it)
    ScopedCurrentHeapSetter heapSetter(pTask->pHeaps[pTask->primaryHeap]);
    reinterpret_cast<TaskCalls*>(pTask)->Prepare();

    // Its record (sead's OffsetList: the node in the record; a null node, or the list's own, ends it)
    constexpr usize kNodeOffset = __builtin_offsetof(TaskRecord, node);
    TaskRecord* pRecord = nullptr;
    ListNode* pNode = static_cast<s32>(pRecords->count) > 0 ? pRecords->head.next : nullptr;
    while (pNode != nullptr) {
        auto* const pCandidate = reinterpret_cast<TaskRecord*>(reinterpret_cast<u8*>(pNode) - kNodeOffset);
        if (pCandidate->pTask == pTask) {
            pRecord = pCandidate;
            break;
        }
        pNode = pCandidate->node.next;
        if (pNode == &pRecords->head) break;
    }

    // Its heaps adjusted as the record's policies say, then its state
    const HeapPolicy* const pPolicies = pRecord->heapPolicies;
    for (s32 i = 0; i < s_TaskHeapCount; ++i) {
        if (pPolicies[i].adjust != 0) pTask->AdjustHeap(i, pPolicies[i].adjustSlack);
    }
    ChangeTaskState(pTask, TaskState::Prepared);
}

}  // namespace sead
