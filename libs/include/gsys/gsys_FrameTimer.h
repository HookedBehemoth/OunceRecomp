#pragma once

#include "nn/os/os_Mutex.h"
#include "nn/os/os_Thread.h"
#include "nn/types.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_OffsetList.h"

namespace game {
struct Proc;
}  // namespace game

namespace sead {
class Heap;
}  // namespace sead

namespace gsys {

/// The frame's time steps. A job thread's core has its own while an actor of a time group with another rate is stepped on it
struct FrameTimer {
    static constexpr u32 CoreCount = 6;
    static constexpr u32 GroupCount = 16;

    struct CoreRecord {
        f32 step = 0.0f;              // +0x00: 1 in a 60 Hz frame
        f32 stepInverse = 0.0f;       // +0x04
        f32 seconds = 0.0f;           // +0x08: the step in seconds
        f32 framesPerSecond = 0.0f;   // +0x0c
        /// The time groups of what runs on the core, one inside another: a ring of which only the end moves
        u32* pGroups = nullptr;       // +0x10
        s32 groupCapacity = 0;        // +0x18
        s32 groupStart = 0;           // +0x1c
        s32 groupCount = 0;           // +0x20
        u8 reserved24[0xc] = {};

        u32& GetGroup(s32 i) {
            const s32 index = groupStart + i;
            return pGroups[index < groupCapacity ? index : index - groupCapacity];
        }
    };

    f32 step = 0.0f;                  // +0x000
    u8 reserved004[4] = {};
    f32 seconds = 0.0f;               // +0x008
    u8 reserved00c[4] = {};
    f32 stepRatio = 0.0f;             // +0x010: the step over 1/60 s (gsys::SetFrameStep): the foliage's and the actors' step rate
    u8 reserved014[4] = {};
    f32 frameTime = 0.0f;             // +0x018: the frame's time: the stars' step, an actor calc's second step, the
                                      // resolution control's frame time
    u8 reserved01c[4] = {};
    CoreRecord cores[CoreCount];      // +0x020
    struct GroupRate {
        f32 rate = 0.0f;
        u8 reserved04[4] = {};
    };
    GroupRate groupRates[GroupCount]; // +0x140: the actor time groups' rates
    f32 groupScale = 0.0f;            // +0x1c0
    u32 coreGroups = 0;               // +0x1c4: four bits a core: the time group it is in (0: the timer's own steps)

    f32 GetGroupRate(u32 group) const { return groupRates[group < GroupCount ? group : 0].rate; }
};
static_assert(NN_OFFSETOF(FrameTimer, stepRatio) == 0x10);
static_assert(NN_OFFSETOF(FrameTimer, frameTime) == 0x18);
static_assert(NN_OFFSETOF(FrameTimer, cores) == 0x20);
static_assert(NN_OFFSETOF(FrameTimer::CoreRecord, groupCount) == 0x20);
static_assert(sizeof(FrameTimer::CoreRecord) == 0x30);
static_assert(NN_OFFSETOF(FrameTimer, groupRates) == 0x140);
static_assert(NN_OFFSETOF(FrameTimer, groupScale) == 0x1c0);
static_assert(NN_OFFSETOF(FrameTimer, coreGroups) == 0x1c4);

/// The job threads' ids ([thread system + 0x80]) and the proc whose job each runs
struct JobThreadIds {
    u8 reserved00[0x20] = {};
    u32 coreThreadIds[6] = {};        // +0x20
    game::Proc* pCoreProcs[6] = {};         // +0x38
    u32 extraThreadId = 0;            // +0x68
    game::Proc* pExtraProc = nullptr;       // +0x70
};
static_assert(NN_OFFSETOF(JobThreadIds, coreThreadIds) == 0x20);
static_assert(NN_OFFSETOF(JobThreadIds, extraThreadId) == 0x68);

/// The step of the procs' jobs that runs now
enum class ProcStepKind : u8 {
    Group = 2,    // the jobs of a phase and a group (0xfe for either: of none)
    Single = 4,   // one proc's after another's
};
struct ProcStep {
    static constexpr u8 None = 0xfe;

    ProcStepKind kind{};
    u8 phase = 0;
    u8 group = 0;
    u8 reserved3 = 0;
};

/// One proc waits for another: its jobs come after the other's
struct ProcOrder {
    game::Proc* pFirst = nullptr;
    game::Proc* pSecond = nullptr;
};

/// *[g_84c9dc40]
struct ThreadSystem {
    u8 reserved000[0x80] = {};
    JobThreadIds* pJobThreads = nullptr;         // +0x080
    u8 reserved088[0x2b0 - 0x88] = {};
    const u32* pProcThreadIds = nullptr;         // +0x2b0: a ring of the threads that run procs
    s32 procThreadCapacity = 0;                  // +0x2b8
    s32 procThreadStart = 0;                     // +0x2bc
    u32 procThreadCount = 0;                     // +0x2c0
    u8 reserved2c4[0x318 - 0x2c4] = {};
    sead::Buffer<ProcOrder> procOrders{};        // +0x318
    u8 reserved328[0x350 - 0x328] = {};
    nn::os::MutexType procOrderMutex;            // +0x350
    u8 reserved370[0x3c8 - 0x370] = {};
    nn::os::MutexType procStateMutex;            // +0x3c8
    /// The procs with a request of their state to be looked at: two lists in turn (procStateList: the one that takes them),
    /// the third the job's own
    sead::OffsetList<game::Proc> procStateLists[3]{};   // +0x3e8
    s32 procStateList = 0;                       // +0x430
    u8 reserved434[4] = {};
    const game::Proc* pStateProc = nullptr;      // +0x438: the one whose state changes now
    u32 frame = 0;                               // +0x440: the frames counted
    u8 reserved444[0x44c - 0x444] = {};
    ProcStep procStep;                           // +0x44c
    u32 mainThreadId = 0;                        // +0x450
    u8 reserved454[0x460 - 0x454] = {};
    s32 procHeapAlignment = 0;                   // +0x460
};
static_assert(NN_OFFSETOF(ThreadSystem, pJobThreads) == 0x80);
static_assert(NN_OFFSETOF(ThreadSystem, procOrders) == 0x318);
static_assert(NN_OFFSETOF(ThreadSystem, procOrderMutex) == 0x350);
static_assert(NN_OFFSETOF(ThreadSystem, procStep) == 0x44c);
static_assert(NN_OFFSETOF(ThreadSystem, procStateLists) == 0x3e8);
static_assert(NN_OFFSETOF(ThreadSystem, pStateProc) == 0x438);
static_assert(NN_OFFSETOF(ThreadSystem, mainThreadId) == 0x450);
static_assert(NN_OFFSETOF(ThreadSystem, procHeapAlignment) == 0x460);
static_assert(NN_OFFSETOF(ThreadSystem, procThreadCount) == 0x2c0);

/// A thread's object, in the thread slot (a sead::Thread)
struct ThreadObject {
    static constexpr u32 Kind_Unk10 = 0x10;

    u8 reserved00[0x88] = {};
    sead::Heap* pCurrentHeap = nullptr;   // +0x88: the heap its allocations take by default
    u8 reserved90[0xa8 - 0x90] = {};
    u32 id = 0;                       // +0xa8
    u8 reservedac[0x24] = {};
    u32 kind = 0;                     // +0xd0
};
static_assert(NN_OFFSETOF(ThreadObject, pCurrentHeap) == 0x88);
static_assert(NN_OFFSETOF(ThreadObject, id) == 0xa8);
static_assert(NN_OFFSETOF(ThreadObject, kind) == 0xd0);

/// [g_84cb4890]
struct ThreadRegistry {
    u8 reserved00[0x48] = {};
    nn::os::TlsSlot threadSlot;       // +0x48
};
static_assert(NN_OFFSETOF(ThreadRegistry, threadSlot) == 0x48);

struct FrameTimer;
extern ThreadSystem* const s_pThreadSystem;
extern const ThreadRegistry* const s_pThreadRegistry;
extern FrameTimer* const s_pFrameTimer;

/// The frame's step, 1 at 60 Hz, and what follows from it for every core and time group
GUEST_CALL() void SetFrameStep(FrameTimer* pTimer, f32 step);

/// The time step of the calling thread: the main thread and the job threads read their core's record
f32 GetFrameStep();
/// The same in seconds
f32 GetFrameSeconds();

/// The calling thread's time steps are the time group's for as long as this is there (group 0, or a thread that is
/// neither the main thread nor a job thread: they stay)
class TimeGroupScope {
public:
    explicit TimeGroupScope(u32 group);
    ~TimeGroupScope();
    TimeGroupScope(const TimeGroupScope&) = delete;
    TimeGroupScope& operator=(const TimeGroupScope&) = delete;

    /// The group's rate over group 0's
    f32 GetRate() const { return m_Rate; }

private:
    u32 m_Group;
    f32 m_Rate = 1.0f;
};

}  // namespace gsys
