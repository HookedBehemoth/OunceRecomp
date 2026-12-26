#include "game/game_ProcMake.h"

#include "game/game_ActorRandom.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/os/os_Atomic.h"

namespace game {

namespace {

constexpr s32 StateNew = 0;
constexpr s32 StateMaking = 1;
constexpr s32 StateMade = 2;
constexpr u32 IsDeleting = 1u << 16;    // stateFlags
constexpr u32 IsMadeAsked = 1u << 17;   // the request to go on from StateMade

sead::Heap* MakeHeap(Proc& proc, sead::Heap* pParent, const ProcMakeArg& arg) {
    constexpr s64 LeastSize = 0x1000;
    constexpr u32 BlockSize = 0x2000;
    constexpr s32 BlockAlignment = 8;
    s64 size = proc.GetHeapSize(&arg) + arg.heapSize;
    if (size < 1) size = arg.heapSize > 0 ? arg.heapSize : LeastSize;
    const auto make = arg.hasPagedHeap == 1 ? &MakePagedProcHeap : &MakeProcHeap;
    return make(size, arg.name, pParent, gsys::s_pThreadSystem->procHeapAlignment, 1, false, BlockSize, BlockAlignment, arg.unk3a);
}

/// Its content, made with the pack it is in as the thread's
ProcMakeResult MakeContent(Proc& proc, ProcMakeArg& arg) {
    engine::res::ThreadPackScope packScope;
    const auto finish = [&](ProcMakeResult result) {
        if (arg.shrinksHeap == 1 && proc.pHeap->IsAdjustable()) proc.pHeap->Adjust();
        if (packScope.pMgr != nullptr) packScope.Leave();
        packScope.saved.Finalize();
        return result;
    };
    if (NN_UTIL_HAS_ANY(arg.pack.flags, engine::res::HandleFlag::Requested)) {
        if (arg.pack.WaitLoad() && arg.pack.Update(nullptr) && arg.pack.IsReady()) {
            packScope.Enter(&arg.pack);
        } else if ((arg.needsPack & 1) != 0) {
            return finish(ProcMakeResult::NoPack);
        }
    }
    {
        const ActorRandomScope random(proc, ActorRandomScope::Step_Making + 0x60);
        if (!proc.MakeParts(proc.pHeap)) return finish(ProcMakeResult::NotMade);
    }
    const ActorRandomScope random(proc, ActorRandomScope::Step_Making + 0x50);
    return finish(static_cast<ProcMakeResult>(proc.Initialize(&arg)));
}

ProcMakeResult Make(Proc& proc, sead::Heap* pParent, ProcMakeArg& arg) {
    if (!proc.Prepare(&arg)) return ProcMakeResult::Refused;
    proc.pHeap = MakeHeap(proc, pParent, arg);
    if (proc.pHeap == nullptr) return ProcMakeResult::NoHeap;
    if (!proc.pHeap->IsFreeable()) {
        auto& flags = reinterpret_cast<engine::res::HeapHeader*>(proc.pHeap)->flags;
        nn::os::AtomicRef<engine::res::HeapFlag>(flags).fetch_and(~engine::res::HeapFlag::Unk2);
    }
    return MakeContent(proc, arg);
}

}  // namespace

// (a twin shows three of the game's type objects different: the class's own casts, which the game's body has inlined
// without them, set the objects at their first use)
bool MakeProc(Proc& proc, sead::Heap* pParent, ProcMakeArg& arg) {
    nn::os::AtomicRef<s32> state(proc.state);
    s32 old = StateNew;
    if (!state.compare_exchange_strong(old, StateMaking)) return false;
    const ProcMakeResult result = Make(proc, pParent, arg);
    proc.OnMade(static_cast<s32>(result), &arg);
    if (result != ProcMakeResult::Made) return false;
    proc.AfterMadeA();
    proc.AfterMadeB();
    proc.AfterMadeC();
    proc.AfterMadeD();
    nn::os::AtomicRef<u32> flags(proc.stateFlags);
    if ((flags.load() & IsDeleting) != 0) return false;
    old = StateMaking;
    if (!state.compare_exchange_strong(old, StateMade)) return false;
    if ((flags.fetch_or(IsMadeAsked) & IsMadeAsked) == 0) QueueProcState(proc);
    return true;
}

}  // namespace game
