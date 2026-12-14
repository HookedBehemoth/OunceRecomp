#pragma once
// The roots of sead's framework classes as the game made them: each has sead's run-time cast (RuntimeTypeInfo's
// checkDerivedRuntimeTypeInfo, which the engine's build makes return the object or null). A cast's type is the class's
// type object, a guarded static of the game's that is only its table of virtual functions: the cast compares its address

#include "engine/engine_Boundary.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_OffsetList.h"

namespace sead {

class Heap;
struct TaskBase;
struct TaskMgr;
/// A task's creation (sead's TaskBase::CreateArg: its factory and heap policies), as far as libs passes it on
struct TaskCreateArg;

/// A class's run-time type (sead's RuntimeTypeInfo::Interface): a guarded static of the game's that is only its table of
/// virtual functions, which a cast compares by address
struct RuntimeTypeInfo {
    const void* pVtable = nullptr;
};

/// A method tree's node (sead::MethodTreeNode), which the game's code calls with its children (its size as the
/// manager's layout bounds it)
struct MethodTreeNode {
    u8 reserved00[0x70];
};

/// sead::MethodTreeMgr, the calc and draw method trees (the framework's +0x40, 0x418 bytes: the calc tree at +0x28, the
/// draw tree at +0x1d8)
struct GUEST_CLASS(vt_sead_method_tree_mgr) MethodTreeMgr {
    u8 reserved000[0x1d8];
    MethodTreeNode drawRoot;          // +0x1d8: the draw tree's root node
    nn::os::MutexType* pTreeMutex;    // +0x248: the trees' lock, if any

    /// The object as the class of the type (this object: the classes derive in one line), else null (+0x0)
    GUEST_VIRTUAL(0x0) MethodTreeMgr* Cast(const RuntimeTypeInfo* pType) const;
    /// Both trees paused (their calc and draw) or neither (pauseAll, +0x30)
    GUEST_VIRTUAL(0x30) void PauseAll(bool pause);
};
static_assert(NN_OFFSETOF(MethodTreeMgr, drawRoot) == 0x1d8);
static_assert(NN_OFFSETOF(MethodTreeMgr, pTreeMutex) == 0x248);

/// The game's method tree manager class's type object (empty until its first use, which sets it to the class's table)
__attribute__((weak)) extern RuntimeTypeInfo s_MethodTreeMgrType;

/// What the framework's run takes besides the root task's creation (sead's Framework::RunArg)
struct FrameworkRunArg {
    u32 prepareStackSize = 0;   // +0x0: the prepare thread's stack (0: the task manager's own)
    s32 preparePriority = -1;   // +0x4: its priority (-1: the task manager's own)
};
static_assert(sizeof(FrameworkRunArg) == 0x8);

/// A framework's virtual functions that are pure in the root's table: any framework class's
struct GUEST_CLASS() FrameworkCalls {
    /// The method tree manager made on the heap (createMethodTreeMgr_, +0x68: the game's frameworks' f_80f47b80)
    GUEST_VIRTUAL(0x68) MethodTreeMgr* CreateMethodTreeMgr(Heap* pHeap);
};

/// sead::Framework, the frameworks' root: the game's framework of the window, and the frame's (agl::DisplayFrame)
struct GUEST_CLASS(vt_sead_framework, vt_window_framework, vt_display_frame) Framework {
    /// The object as the class of the type object (that class or one derived from it), else null (+0x0)
    GUEST_VIRTUAL(0x0) void* Cast(const void* pType) const;
    /// A method's frame buffer (getMethodFrameBuffer, +0x38: the window's, methods 2 to 4: its frame buffer at +0x118;
    /// the root asks +0x30), else null
    GUEST_VIRTUAL(0x38) void* GetMethodFrameBuffer(s32 method) const;
    /// Before the run makes anything, with its heap (initRun_, +0x50)
    GUEST_VIRTUAL(0x50) void InitRun(Heap* pHeap);
    /// After the run, with its heap (quitRun_, +0x58: the game's frameworks do nothing)
    GUEST_VIRTUAL(0x58) void QuitRun(Heap* pHeap);
    /// The run itself (runImpl_, +0x60: the game frameworks' agl::DisplayFrame::RunGame, which never returns)
    GUEST_VIRTUAL(0x60) void RunImpl();

    /// The run nnMain calls (run, +0x20): the method tree manager on a heap of its own (adjusted to it), the task manager
    /// with the root task's creation and the run arguments, then the run itself and its end
    GUEST_REPLACE(sead_framework_run) void Run(Heap* pHeap, const TaskCreateArg& rootCreateArg, const FrameworkRunArg& runArg);

    const void* pVtable = nullptr;               // +0x00
    u8 reserved08[0x38 - 0x08] = {};
    TaskMgr* pTaskMgr = nullptr;                 // +0x38
    MethodTreeMgr* pMethodTreeMgr = nullptr;     // +0x40
    Heap* pMethodTreeMgrHeap = nullptr;          // +0x48: its heap ("sead::MethodTreeMgr")
};
static_assert(NN_OFFSETOF(Framework, pTaskMgr) == 0x38);
static_assert(NN_OFFSETOF(Framework, pMethodTreeMgrHeap) == 0x48);

/// sead::GameFramework, the two frameworks with a frame: the window's and the frame's (agl::DisplayFrame)
struct GUEST_CLASS(vt_window_framework, vt_display_frame) GameFramework : Framework {
    /// The startup tasks waited for (+0xc0: both frameworks' agl::DisplayFrame::WaitStartupTasks)
    GUEST_VIRTUAL(0xc0) void WaitStartup();
    /// The main loop (mainLoop, +0xd8 of both: RunLoop)
    [[noreturn]] GUEST_VIRTUAL(0xd8) void MainLoop();
    /// One frame (procFrame, +0xe0: the frame's agl::DisplayFrame::RunFrame, the window's its own)
    GUEST_VIRTUAL(0xe0) void ProcFrame();

    /// The main loop (mainLoop, +0xd8 of both): procFrame for ever
    [[noreturn]] GUEST_REPLACE(frame_main_loop) void RunLoop();
};

/// sead::TaskMgr, the tasks' manager (the frame's +0x38)
struct TaskMgr {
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
    static_assert(NN_OFFSETOF(TaskRecord, heapPolicies) == 0x20);
    static_assert(NN_OFFSETOF(TaskRecord, node) == 0xe0);
    /// A task's states (changeTaskState_'s)
    enum class TaskState : s32 {
        Prepared = 2,
    };

    /// The task manager's making's argument (sead's TaskMgr::InitializeArg)
    struct InitializeArg {
        explicit InitializeArg(const TaskCreateArg& rootCreateArg) : pRootTaskCreateArg(&rootCreateArg) {}

        u32 createQueueSize = 0x20;            // +0x00
        u32 prepareStackSize = 0x100;          // +0x04
        s32 preparePriority = -1;              // +0x08
        u8 reserved0c[4] = {};
        const TaskCreateArg* pRootTaskCreateArg;   // +0x10: the root task's
        Heap* pHeap = nullptr;                 // +0x18
        Framework* pFramework = nullptr;       // +0x20
    };
    static_assert(sizeof(InitializeArg) == 0x28);

    nn::os::MutexType mutex;           // +0x00: its lock (sead's CriticalSection)
    Framework* pFramework = nullptr;   // +0x20: the game's framework
    u8 reserved28[0x10] = {};
    TList<TaskBase*> prepareList;      // +0x38: the tasks to prepare
    u8 reserved50[0xf0 - 0x50] = {};
    ListImpl* pRecords = nullptr;      // +0xf0: the created tasks' records (by TaskRecord::node: the game's code knows its place)
    u8 reserved0f8[0x100 - 0xf8] = {};
    TaskBase* pRootTask = nullptr;     // +0x100: the root task, once it is made

    /// The task manager made on the argument's heap (0x278 bytes) with its heaps, the root task's creation requested
    /// (TaskMgr::initialize, sead_task_mgr_create)
    GUEST_CALL(sead_task_mgr_create) static TaskMgr* Initialize(const InitializeArg& arg);
    /// A step of the startup (the framework's startup loop's, under the draw context's lock): the next task to prepare
    /// prepared, then the next creation done
    GUEST_REPLACE(sead_task_mgr_startup_step) void StepStartup();
    /// The queue's next task created, or a prepared one started (sead_task_mgr_create_next)
    GUEST_CALL(sead_task_mgr_create_next) void CreateNext();

    /// Before a frame's calc: its pre method tree under its lock, then its destroy and create requests
    GUEST_CALL(frame_task_mgr_pre) void BeforeFrame();
    /// The first task to prepare prepared on the calling thread (doPrepare_): its primary heap current, its prepare, its
    /// heaps adjusted as its record says, then its state Prepared
    GUEST_REPLACE(sead_task_mgr_prepare_next) void PrepareNext();
    /// A task's state changed, under the lock (changeTaskState_)
    GUEST_CALL(sead_task_mgr_change_state) void ChangeTaskState(TaskBase* pTask, TaskState state);
};

static_assert(NN_OFFSETOF(TaskMgr, pFramework) == 0x20);
static_assert(NN_OFFSETOF(TaskMgr, prepareList) == 0x38);
static_assert(NN_OFFSETOF(TaskMgr, pRecords) == 0xf0);
static_assert(NN_OFFSETOF(TaskMgr, pRootTask) == 0x100);

/// How many heaps a task has (sead's HeapArray's: its policies and heaps are indexed below it)
__attribute__((weak)) extern const s32 s_TaskHeapCount;

/// What a frame buffer's clear clears (sead::FrameBuffer's clear flags)
enum class FrameBufferClear : u32 {
    None = 0,
    Color = 1u << 0,
    Depth = 1u << 1,
    Stencil = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(FrameBufferClear)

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

/// sead::TaskBase, the tasks' root
struct GUEST_CLASS(vt_sead_task_base) TaskBase {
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
static_assert(NN_OFFSETOF(TaskBase, pHeaps) == 0x80);
static_assert(NN_OFFSETOF(TaskBase, primaryHeap) == 0xa4);
static_assert(NN_OFFSETOF(TaskBase, pTaskMgr) == 0xa8);

}  // namespace sead
