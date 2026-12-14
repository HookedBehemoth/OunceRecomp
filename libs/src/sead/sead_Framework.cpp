// sead's framework: the run nnMain calls (docs/direct/boot-to-main-loop.md), the main loop (docs/direct/frame-loop.md),
// the task manager's startup step and prepare
#include "sead/sead_Framework.h"

#include "nn/util/util_ContainerOf.h"

#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

namespace sead {

void Framework::Run(Heap* pHeap, const TaskCreateArg& rootCreateArg, const FrameworkRunArg& runArg) {
    InitRun(pHeap);
    const SafeString treeHeapName("sead::MethodTreeMgr");
    Heap* const pTreeHeap = CreateExpHeap(0, treeHeapName, pHeap, 8, 1, false);
    pMethodTreeMgr = reinterpret_cast<FrameworkCalls*>(this)->CreateMethodTreeMgr(pTreeHeap);
    pTreeHeap->Adjust();
    pMethodTreeMgrHeap = pTreeHeap;

    TaskMgr::InitializeArg arg(rootCreateArg);
    if (runArg.prepareStackSize != 0) arg.prepareStackSize = runArg.prepareStackSize;
    if (runArg.preparePriority != -1) arg.preparePriority = runArg.preparePriority;
    arg.pHeap = pHeap;
    arg.pFramework = this;
    pTaskMgr = TaskMgr::Initialize(arg);
    RunImpl();
    QuitRun(pHeap);
}

void GameFramework::RunLoop() {
    for (;;) ProcFrame();
}

void TaskMgr::StepStartup() {
    // (the game reads the current thread here, sead's ThreadMgr through its TLS slot, and drops it)
    PrepareNext();
    CreateNext();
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

    // Its record (the game reads a missing one's policies at null, as this does)
    TaskRecord* pRecord = nullptr;
    for (ListNode* pNode = pRecords->front(); pNode != nullptr; pNode = pRecords->next(pNode)) {
        TaskRecord* const pCandidate = nn::util::ContainerOf(pNode, &TaskRecord::node);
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
