#include "engine/engine_Resource.h"
#include "game/game_GameModule.h"
#include "game/game_HeapBudgets.h"
#include "gsys/gsys_RmRootArg.h"
#include "host/host_Log.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"

namespace game {

namespace {

constexpr s64 kFromParent = 0;      // MakeExpHeap: as much as the parent can give
constexpr s64 kSmallestHeap = 0x109;   // (what a heap needs for itself)

/// The heap that a module's stage gets: of its budget, or none
sead::Heap* MakeHeap(const Module& module, s64 budget, s64 measures, sead::Heap* pParent) {
    constexpr s32 kAlignment = 8;
    const sead::SafeString name(module.GetName());
    if (budget == 0) return nullptr;
    if (static_cast<s32>(measures) != 0) {
        if (static_cast<s32>(measures) != 1) return nullptr;
        budget = kFromParent;
    } else if (budget < 0) {
        budget = kFromParent;
    } else if (budget < kSmallestHeap) {
        return nullptr;
    }
    return engine::res::MakeExpHeap(static_cast<u64>(budget), &name, pParent, kAlignment, 1, true);
}

void RunStage(Module& module, ModuleStage stage, ModuleContext& context) {
    switch (stage) {
        case ModuleStage::Create: return module.Create(context);
        case ModuleStage::AfterCreate: return module.AfterCreate(context);
        case ModuleStage::Third: return module.RunThird(context);
        case ModuleStage::Fourth: return module.RunFourth(context);
        case ModuleStage::Last: return module.RunLast(context);
    }
    __builtin_unreachable();
}

}  // namespace

void GameModule::RunModuleStage(Module* const* ppModule, Module* const* ppModules, ModuleContext& context, ModuleFactory& factory, sead::Buffer<ModuleArg*>& args,
                                sead::Buffer<s64>& budgets, sead::Heap* pParent, sead::Heap* pArgHeap, ModuleStage stage, s64, bool makesArg, bool deletesArg,
                                u8 skipped, s64 measures) {
    const u32 kind = static_cast<u32>(ppModule - ppModules);
    const s32 index = static_cast<u8>(kind);
    Module& module = **ppModule;
    if (makesArg) {
        module.pStep = pStep;
        ModuleArg* pArg = factory.CreateArg(kind, pArgHeap);
        if (static_cast<ModuleKind>(index) == ModuleKind::SceneRoot) static_cast<gsys::RmRootArg*>(pArg)->SetPicture();
        args.get(index) = pArg;
    }
    if (index == skipped) return;

    s64& budget = budgets.get(index);
    context.pHeap = MakeHeap(module, budget, measures, pParent);
    context.pArg = args.get(index);
    RunStage(module, stage, context);
    if (sead::Heap* pHeap = context.pHeap; pHeap != nullptr) {
        if (pHeap->IsEmpty()) {
            pHeap->Destroy();
        } else {
            pHeap->Adjust();
            if (budget >= 1) {
                budget -= static_cast<s64>(context.pHeap->GetSize());
                if (budget < 0) host::Fatal("game: the heap of the module %s is %lld bytes over its budget", module.GetName(), static_cast<long long>(-budget));
                if (budget == 0 && measures == 1) budget = 1;   // (0: it gets no heap)
            } else if (budget < 0 && s_pHeapBudgets != nullptr) {
                const sead::SafeString name(module.GetName());
                if (!s_pHeapBudgets->Read(name).isThere) host::Fatal("game: the heap of the module %s has no budget", name.cstr());
            }
        }
    }
    if (deletesArg && context.pArg != nullptr) context.pArg->Delete();
}

}  // namespace game
