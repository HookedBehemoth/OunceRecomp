#pragma once
// The game's frame as a graph of tasks, each queued when those before it are done and run by one or several workers: the
// actors' phases, the physics, the animations (the actors' executor threads and the main thread are its workers)

#include "engine/engine_Boundary.h"
#include "gsys/gsys_PointerRing.h"
#include "nn/os/os_LightEvent.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "sead/sead_Buffer.h"

namespace engine {

struct TaskGraph;
struct TaskNode;

/// What a shared task gets
struct TaskContext {
    TaskGraph* pGraph;
    TaskNode* pNode;
    s32 unk10 = 1;
};

/// What a node runs: a task for one worker, or one that several share the work of (game::RunActorJobs)
struct GUEST_CLASS() Task {
    GUEST_VIRTUAL(0x10) void Run();
};
struct GUEST_CLASS() SharedTask {
    GUEST_VIRTUAL(0x10) void Run(TaskContext* pContext);
};

/// Decides when a node is ready how many workers are to run it
struct GUEST_CLASS() TaskGate {
    static constexpr u32 CountMask = 0xffff;   // 0: the node is passed over
    static constexpr u32 AnyIsDone = 1u << 16; // done as soon as the workers that have started are

    GUEST_VIRTUAL(0x0) u32 GetRunCount(u64 task);
};

struct TaskEdge {
    TaskNode* pNode;
    TaskEdge* pNext;
    TaskEdge* pPrevious;
};

struct TaskNode {
    static constexpr u64 IsShared = 1;
    static constexpr s16 Priority_Normal = 0;
    static constexpr s16 Priority_First = -2;
    static constexpr s32 AnyCore = 0x21;

    /// `state`
    static constexpr u16 LeftMask = 0x7f;        // the runs no worker has taken yet
    static constexpr u16 RunningOne = 0x80;
    static constexpr u16 RunningMask = 0x3f80;
    static constexpr u16 HasEnded = 0x4000;      // one run at least
    static constexpr u16 AnyIsDone = 0x8000;     // TaskGate::AnyIsDone

    u64 task;                    // +0x00: a Task, or a SharedTask with IsShared; 0: nothing to run
    u8 reserved08[4];
    s16 priority;                // +0x0c
    u8 isSecondLoad;             // +0x0e: counted apart in the workers' load
    u8 reserved0f;
    s32 core;                    // +0x10: the one worker that may run it, or AnyCore
    u32 colour;                  // +0x14
    TaskGate* pGate;             // +0x18: null: as `state` has it
    TaskEdge after;              // +0x20: the head of the nodes that wait for it
    u16 state;                   // +0x38
    s32 waitCount;               // +0x3c: the nodes it waits for

    /// Takes a run. False when the node is done already; *pLeft: the runs there were
    bool Take(u32* pLeft);
};
static_assert(NN_OFFSETOF(TaskNode, core) == 0x10);
static_assert(NN_OFFSETOF(TaskNode, state) == 0x38);
static_assert(sizeof(TaskNode) == 0x40);

/// What is told of the task a worker runs
struct TaskNote {
    u64 task;
    u32 colour;
    u8 isStart;                  // else its end
};
struct GUEST_CLASS() TaskObserver {
    GUEST_VIRTUAL(0x0) void OnTask(TaskNote* pNote);
};

struct TaskWorker {
    /// `pending` below a node's address
    static constexpr u64 Pending_None = 0;
    static constexpr u64 Pending_Idle = 1;       // it is about to wait for its event

    enum Flag : u32 {
        Flag_Runs = 1u << 0,
        Flag_Stops = 1u << 1,
    };

    u8 reserved00[8];
    u64 pending;                 // +0x08: the next node handed to it alone (atomic)
    u32 flags;                   // +0x10: atomic
    u8 reserved14[4];
    TaskNode** pHanded;          // +0x18: a ring of those after it
    s32 handedCapacity;          // +0x20
    s32 handedStart;             // +0x24
    s32 handedCount;             // +0x28
    u8 reserved2c[0x70 - 0x2c];
    nn::os::MutexType handedMutex;   // +0x70
    u8 reserved90[0xb0 - 0x90];
    nn::os::LightEventType event;    // +0xb0: there is work
    u8 reservedbc[4];
    TaskObserver* pObserver;     // +0xc0
    TaskNote note;               // +0xc8
    s32 core;                    // +0xd8
    u64* pLoads;                 // +0xe0: a byte a core, not core 0's: the tasks that run on it, those of isSecondLoad in the upper half

    /// One task more or less on its core
    void AddLoad(bool isSecond);
    void RemoveLoad(bool isSecond);
    void Wait();
    /// The next node handed to it, or null
    TaskNode* TakeHanded();
    /// Wakes it when it waits. False: it does not
    bool Wake();
};
static_assert(NN_OFFSETOF(TaskWorker, handedMutex) == 0x70);
static_assert(NN_OFFSETOF(TaskWorker, event) == 0xb0);
static_assert(NN_OFFSETOF(TaskWorker, note) == 0xc8);
static_assert(NN_OFFSETOF(TaskWorker, pLoads) == 0xe0);

struct TaskGraph {
    static constexpr s32 LevelCount = 3;
    static constexpr u32 IsDone = 1u << 1;   // `flags`

    /// The nodes of a priority: those with runs left for further workers, and before them those that became ready
    struct Level {
        gsys::PointerRing<TaskNode> started;
        gsys::PointerRing<TaskNode> ready;
    };

    /// Runs tasks until the graph is done or the worker is to stop
    GUEST_REPLACE() void Run(TaskWorker& worker);
    /// The node's last predecessor is done: queues it, or passes it over
    GUEST_REPLACE() void MakeReady(TaskNode& node);

    u8 reserved000[0x30];
    sead::Buffer<TaskWorker*> workers;   // +0x030
    Level levels[LevelCount];            // +0x040: the first first
    u8 reserved130[0x10];
    TaskNode last;                       // +0x140
    s32 pollingCore;                     // +0x180: its worker does not wait for its event
    u32 flags;                           // +0x184: atomic

private:
    void Finish(TaskNode& node);
    void Release(TaskNode& node);
    /// A node this worker may run, or null
    TaskNode* TakeQueued(const TaskWorker& worker, s32* pLeft, bool* pIsHanded);
    void HandTo(s32 core, TaskNode& node);
    void WakeWorkers(s32 count);
    s32 CountQueued(s32 level, bool withStarted) const;
};
static_assert(NN_OFFSETOF(TaskGraph, levels) == 0x40);
static_assert(NN_OFFSETOF(TaskGraph, last) == 0x140);
static_assert(NN_OFFSETOF(TaskGraph, flags) == 0x184);

}  // namespace engine
