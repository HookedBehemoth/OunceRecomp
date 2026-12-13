#pragma once
// The roots of sead's framework classes as the game made them: each has sead's run-time cast (RuntimeTypeInfo's
// checkDerivedRuntimeTypeInfo, which the engine's build makes return the object or null). A cast's type is the class's
// type object, a guarded static of the game's that is only its table of virtual functions: the cast compares its address

#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_OffsetList.h"

namespace sead {

/// sead::Framework, the frameworks' root: the game's framework of the window, and the frame's (agl::DisplayFrame)
struct GUEST_CLASS(vt_sead_framework, vt_window_framework, vt_display_frame) Framework {
    /// The object as the class of the type object (that class or one derived from it), else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
    /// A method's frame buffer (getMethodFrameBuffer, +0x38: the window's, methods 2 to 4: its frame buffer at +0x118;
    /// the root asks +0x30), else null
    GUEST_VIRTUAL(0x38) void* GetMethodFrameBuffer(s32 method) const;
};

/// sead::GameFramework, the two frameworks with a frame: the window's and the frame's (agl::DisplayFrame)
struct GUEST_CLASS(vt_window_framework, vt_display_frame) GameFramework : Framework {
    /// One frame (procFrame, +0xe0: the frame's agl::DisplayFrame::RunFrame, the window's its own)
    GUEST_VIRTUAL(0xe0) void ProcFrame();

    /// The main loop (mainLoop, +0xd8 of both): procFrame for ever
    [[noreturn]] GUEST_REPLACE(frame_main_loop) void RunLoop();
};

class Heap;
struct TaskBase;

/// sead::TaskMgr, the tasks' manager (the frame's +0x38)
struct TaskMgr {
    /// The node of a task in a list of the manager's (sead's TListNode<TaskBase*>)
    struct TaskNode : ListNode {
        TaskBase* pTask = nullptr;   // +0x10
        void* pList = nullptr;       // +0x18
    };
    /// A heap's policy in a task's creation record (sead's HeapPolicy, as far as the prepare reads it)
    struct HeapPolicy {
        u32 size = 0;          // +0x00
        u32 createSlack = 0;   // +0x04
        u32 adjustSlack = 0;   // +0x08: what is left free when the heap is adjusted
        u8 adjust = 0;         // +0x0c: the heap is adjusted after the task's prepare
        u8 reserved0d[0xb] = {};
    };
    static_assert(sizeof(HeapPolicy) == 0x18);
    /// A created task's record (its node at +0xe0 in the records' list)
    struct TaskRecord {
        TaskBase* pTask = nullptr;            // +0x00
        u8 reserved08[0x18] = {};
        HeapPolicy heapPolicies[4];           // +0x20: by heap (s_TaskHeapCount of them)
        u8 reserved080[0xe0 - 0x80] = {};
        ListNode node{};                      // +0xe0
    };
    static_assert(__builtin_offsetof(TaskRecord, heapPolicies) == 0x20);
    static_assert(__builtin_offsetof(TaskRecord, node) == 0xe0);
    /// A task's states (changeTaskState_'s)
    enum class TaskState : s32 {
        Prepared = 2,
    };

    nn::os::MutexType mutex;           // +0x00: its lock (sead's CriticalSection)
    Framework* pFramework = nullptr;   // +0x20: the game's framework
    u8 reserved28[0x10] = {};
    ListNode prepareHead{};            // +0x38: the tasks to prepare (TaskNode; sead's ListImpl: the head's next is the
                                       // first, the head ends it)
    s32 prepareCount = 0;              // +0x48
    u8 reserved4c[0xf0 - 0x4c] = {};
    OffsetList<TaskRecord>* pRecords = nullptr;   // +0xf0: the created tasks' records (at TaskRecord::node)

    /// Before a frame's calc: its pre method tree under its lock, then its destroy and create requests
    GUEST_CALL(frame_task_mgr_pre) void BeforeFrame();
    /// The first task to prepare prepared on the calling thread (doPrepare_): its primary heap current, its prepare, its
    /// heaps adjusted as its record says, then its state Prepared
    GUEST_REPLACE(sead_task_mgr_prepare_next) void PrepareNext();
    /// A task's state changed, under the lock (changeTaskState_)
    GUEST_CALL(sead_task_mgr_change_state) void ChangeTaskState(TaskBase* pTask, TaskState state);
};

/// How many heaps a task has (sead's HeapArray's: its policies and heaps are indexed below it)
__attribute__((weak)) extern const s32 s_TaskHeapCount;

/// sead::FrameBuffer, the frame buffers' root: agl's render buffers and the window's frame buffer (agl::RenderBuffer)
struct GUEST_CLASS(vt_sead_frame_buffer, vt_render_buffer, vt_render_buffer_b, vt_window_frame_buffer) FrameBuffer {
    /// The object as the class of the type object, else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
};

/// A task's virtual functions past the root's (whose table stops at +0x40): any task class's
struct GUEST_CLASS() TaskCalls {
    /// prepare (+0x50): what it makes before it runs, on its primary heap (gsys's system task's: dta_pool_config_read)
    GUEST_VIRTUAL(0x50) void Prepare();
};

/// sead::TaskBase, the tasks' root: the frame's draw tree (agl::DisplayFrame's) is one
struct GUEST_CLASS(vt_sead_task_base, vt_sead_root_task) TaskBase {
    static constexpr s32 MaxHeaps = 4;

    /// The object as the class of the type object, else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
    /// A heap adjusted when it is not yet (adjustHeapWithSlack: the slack allocated over the adjust, then freed)
    GUEST_CALL(sead_task_adjust_heap) void AdjustHeap(s32 index, u32 slack);
    /// Each of its heaps not adjusted yet adjusted, under its manager's lock (adjustHeapAll)
    GUEST_CALL(sead_task_adjust_heap_all) void AdjustHeaps();

    const void* pVirtuals = nullptr;    // +0x000
    u8 reserved008[0x80 - 0x8] = {};
    Heap* pHeaps[MaxHeaps] = {};        // +0x080: its heaps (sead's HeapArray)
    u8 heapAdjusted[MaxHeaps] = {};     // +0x0a0
    s32 primaryHeap = 0;                // +0x0a4: the index of the one it is made in
    TaskMgr* pTaskMgr = nullptr;        // +0x0a8
};
static_assert(__builtin_offsetof(TaskBase, pHeaps) == 0x80);
static_assert(__builtin_offsetof(TaskBase, primaryHeap) == 0xa4);
static_assert(__builtin_offsetof(TaskBase, pTaskMgr) == 0xa8);

}  // namespace sead
