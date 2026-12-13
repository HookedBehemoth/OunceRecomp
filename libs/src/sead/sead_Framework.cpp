// sead's framework: the main loop (docs/direct/frame-loop.md), the task manager's prepare
#include "sead/sead_Framework.h"

#include "sead/sead_Heap.h"

namespace sead {

void GameFramework::RunLoop() {
    for (;;) ProcFrame();
}

void TaskMgr::PrepareNext() {
    nn::os::LockMutex(&mutex);
    const TListNode<TaskBase*>* const pFirst = prepareList.first();
    if (pFirst == nullptr) {
        nn::os::UnlockMutex(&mutex);
        return;
    }
    TaskBase* const pTask = pFirst->data;
    nn::os::UnlockMutex(&mutex);
    if (pTask == nullptr) return;

    // (its primary heap current for the prepare and what follows it)
    ScopedCurrentHeapSetter heapSetter(pTask->pHeaps[pTask->primaryHeap]);
    reinterpret_cast<TaskCalls*>(pTask)->Prepare();

    // Its record
    TaskRecord* pRecord = nullptr;
    for (TaskRecord* pCandidate = pRecords->front(); pCandidate != nullptr; pCandidate = pRecords->next(pCandidate)) {
        if (pCandidate->pTask == pTask) {
            pRecord = pCandidate;
            break;
        }
    }

    // Its heaps adjusted as the record's policies say, then its state
    const HeapPolicy* const pPolicies = pRecord->heapPolicies;
    for (s32 i = 0; i < s_TaskHeapCount; ++i) {
        if (pPolicies[i].adjust != 0) pTask->AdjustHeap(i, pPolicies[i].adjustSlack);
    }
    ChangeTaskState(pTask, TaskState::Prepared);
}

}  // namespace sead
