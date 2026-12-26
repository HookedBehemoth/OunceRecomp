#pragma once

#include "engine/engine_Boundary.h"
#include "engine/engine_HoldSet.h"
#include "nn/os/os_Mutex.h"
#include "nn/types.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_Buffer.h"

namespace agl {
struct DisplayFrame;
}  // namespace agl
namespace gsys {
struct FrameTimer;
}  // namespace gsys
namespace sead {
class Heap;
class SafeString;
}  // namespace sead

namespace game {

struct JobGraph;
struct JobGraphDesc;
struct JobGraphPool;
struct Module;
struct ModuleArg;
struct ModuleContext;
struct ModuleFactory;
enum class ModuleStage : u64;

/// GameModule::flags
enum class ModuleFlag : u32 {
    None = 0,
    FixesRate = 1u << 0,      // the frame's rate does not follow the frames' times
    LogicLast = 1u << 1,      // the logic's graph runs on beside the frame before, and is waited for first
    IsLogicBuilt = 1u << 2,   // it runs since the frame before
    RunsGraphs = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(ModuleFlag)

/// The game's module as its framework's task: a frame's calc
struct GameModule {
    /// What asks for groups to be held, by the bits of the set
    struct HoldRequest {
        u8 reserved00[0xc];
        u32 bits[4];       // +0x0c
        u32 isSet;         // +0x1c
    };
    struct TaskArg {
        u8 reserved00[0x20];
        agl::DisplayFrame* pFrame;   // +0x20
    };
    /// The step that the game's code reads, by the calling thread's core
    struct Step {
        f32 seconds;
        f32 step;   // 1 in a 60 Hz frame
    };

    u8 reserved000[0xa8];
    TaskArg* pTaskArg;               // +0x0a8
    u8 reserved0b0[0x450 - 0xb0];
    s32 holdRequestCount;            // +0x450
    u8 reserved454[4];
    HoldRequest* pHoldRequests;      // +0x458
    u8 reserved460[0x480 - 0x460];
    engine::HoldSet holds;           // +0x480: this frame's
    u8 reserved498[0x4b8 - 0x498];
    JobGraphPool* pGraphPool;        // +0x4b8
    JobGraph* pGraph;                // +0x4c0
    const JobGraphDesc* pLogic;      // +0x4c8: the actors' and the scene's jobs
    const JobGraphDesc* pBefore;     // +0x4d0: the jobs ahead of a frame's logic
    const JobGraphDesc* pAfter;      // +0x4d8: and those after it
    u8 reserved4e0[8];
    Step* pStep;                     // +0x4e8
    u8 reserved4f0[0xd38 - 0x4f0];
    ModuleFlag flags;                // +0xd38
    u8 reservedd3c[0xd48 - 0xd3c];
    s32 fixedRate;                   // +0xd48: in frames a second, for a display of a variable rate
    s8 fixedInterval;                // +0xd4c: in the display's
    u8 reservedd4d;
    u8 wasFreeRunning;               // +0xd4e: agl::DisplayFrame::vsyncFreeRun as it was last
    u8 reservedd4f;
    u32 frame;                       // +0xd50: ~0: the next is the first
    u8 reservedd54[4];
    f64 clock;                       // +0xd58: the steps' sum
    nn::os::MutexType mutex;         // +0xd60

    /// A frame of the game: its step (the frame's own time: ounce_FrameTime.h), what its pauses hold, and its graphs of jobs. In a frozen
    /// world the step is 0 and the physics are held (DEVIATION(world-freeze))
    GUEST_REPLACE() void Calc();
    /// A stage of a module's making at boot: its argument made first (makesArg), a heap of its budget for the stage, which is then shrunk to
    /// what it holds and taken from the budget, and the argument given back (deletesArg). skipped: that module gets its argument alone.
    /// measures: 1: its heap takes what the parent has, other values but 0: none. The scene root's argument gets the picture's sizes here
    /// (ounce_Picture.h)
    GUEST_REPLACE() void RunModuleStage(Module* const* ppModule, Module* const* ppModules, ModuleContext& context, ModuleFactory& factory,
                                        sead::Buffer<ModuleArg*>& args, sead::Buffer<s64>& budgets, sead::Heap* pParent, sead::Heap* pArgHeap,
                                        ModuleStage stage, s64 adjustment, bool makesArg, bool deletesArg, u8 skipped, s64 measures);

private:
    void FollowDisplay(agl::DisplayFrame& displayFrame);
    f32 CalcStep(const agl::DisplayFrame& displayFrame);
    void BeginFrame(f32 step);
    void RunGraph(const JobGraphDesc& desc);
    void CollectHolds();
    void SignalFrame();
};
/// What a module is made with
struct GUEST_CLASS(vt_scene_root_arg) ModuleArg {
    GUEST_VIRTUAL(0x10) void Delete();

    void* pVtable;
};
struct ModuleContext {
    sead::Heap* pHeap;      // +0x00: the stage's, or null
    u8 reserved08[0x28];
    ModuleArg* pArg;        // +0x30
};
/// The modules, by their places in the game's list
enum class ModuleKind : s32 {
    SceneRoot = 4,   // gsys::RmRoot
};
/// The stages in their order, as the boot names them: slots of Module's table
enum class ModuleStage : u64 {
    Create = 0x38,
    AfterCreate = 0x48,
    Third = 0x50,
    Fourth = 0x58,
    Last = 0x60,
};
/// A part of the game that is made at boot and has a step in each frame
struct GUEST_CLASS(vt_scene_root) Module {
    GUEST_VIRTUAL(0x38) void Create(ModuleContext& context);
    GUEST_VIRTUAL(0x48) void AfterCreate(ModuleContext& context);
    GUEST_VIRTUAL(0x50) void RunThird(ModuleContext& context);
    GUEST_VIRTUAL(0x58) void RunFourth(ModuleContext& context);
    GUEST_VIRTUAL(0x60) void RunLast(ModuleContext& context);
    GUEST_VIRTUAL(0xc8) const char* GetName() const;

    void* pVtable;
    GameModule::Step* pStep;   // +0x08
};
/// What the game's own code gives its modules
struct GUEST_CLASS(vt_module_factory) ModuleFactory {
    GUEST_VIRTUAL(0x68) ModuleArg* CreateArg(u32 kind, sead::Heap* pHeap);

    void* pVtable;
};
static_assert(NN_OFFSETOF(ModuleContext, pArg) == 0x30);
static_assert(sizeof(GameModule::HoldRequest) == 0x20);
static_assert(NN_OFFSETOF(GameModule, holdRequestCount) == 0x450);
static_assert(NN_OFFSETOF(GameModule, holds) == 0x480);
static_assert(NN_OFFSETOF(GameModule, pGraphPool) == 0x4b8);
static_assert(NN_OFFSETOF(GameModule, pStep) == 0x4e8);
static_assert(NN_OFFSETOF(GameModule, flags) == 0xd38);
static_assert(NN_OFFSETOF(GameModule, fixedRate) == 0xd48);
static_assert(NN_OFFSETOF(GameModule, frame) == 0xd50);
static_assert(NN_OFFSETOF(GameModule, clock) == 0xd58);
static_assert(NN_OFFSETOF(GameModule, mutex) == 0xd60);

/// The graph made of a description's jobs, and run: this thread takes its share, then waits for the workers
GUEST_CALL() void BuildJobGraph(JobGraphPool* pPool, JobGraph* pGraph, const JobGraphDesc* pDesc);
GUEST_CALL() void RunJobGraph(JobGraphPool* pPool);

/// The physics' step and the rate of its time, which a hold of theirs stops
struct PhysicsSystem;
GUEST_CALL() void SetPhysicsStep(PhysicsSystem* pPhysics, const engine::HoldSet* pHolds, f32 step);
GUEST_CALL() void SetPhysicsRate(PhysicsSystem* pPhysics, const engine::HoldSet* pHolds, f32 rate);
extern PhysicsSystem* const s_pPhysicsSystem;
/// Keeps the set and acts on two of its groups (which system: not known)
struct HoldsTaker;
GUEST_CALL() void TakeHolds(HoldsTaker* pTaker, const engine::HoldSet* pHolds);
extern HoldsTaker* const s_pHoldsTaker;

/// The game's own part of the frame's begin
struct GUEST_CLASS() ModuleListener {
    GUEST_VIRTUAL(0x30) void OnFrame(const engine::HoldSet* pHolds);
};
extern ModuleListener* const s_pModuleListener;

/// A change asked for while the graphs run, made after them
struct LateSwitch {
    struct GUEST_CLASS() Target {
        GUEST_VIRTUAL(0x90) void Switch(bool isOn);
    };

    u8 reserved00[0x68];
    Target* pTarget;   // +0x68
    u8 reserved70[0xa4 - 0x70];
    u8 request;        // +0xa4: 0: none; bit 0: on

    void Apply();
};
static_assert(NN_OFFSETOF(LateSwitch, request) == 0xa4);
extern LateSwitch* const s_pLateSwitch;

}  // namespace game
