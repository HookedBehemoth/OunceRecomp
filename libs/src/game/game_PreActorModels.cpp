// The pre-actors' models: the types' models in the list's group

#include "game/game_PreActorRenderer.h"
#include "agl/agl_TextureTexels.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/os/os_Atomic.h"
#include "sead/sead_Heap.h"

namespace game {

void PreActorRenderer::RegisterModels(PreActorList& list) {
    list.animatedCount = 0;
    for (s32 i = 0; i < groupCount; ++i) {
        const PreActorGroup& group = *ppGroups[i];
        if ((group.range.countAndFlags & PreActorGroup::Flag_ModelReady) == 0) continue;
        gsys::ModelUnit* const pModel = s_pPlacementManager->GetTypeModel(group.range.typeIndex);
        if (pModel == nullptr) continue;
        // (the engine's allocation context on the stack: the thread's current heap)
        gsys::SetupAllocContext context;
        context.pVtable = engine::pSetupAllocContextVtable;
        sead::Heap* const pHeap = sead::GetCurrentHeap();
        context.pAllocator = pHeap;
        context.pGpuHeap = pHeap;
        context.pUnk18 = agl::s_pScratchHeap != nullptr ? agl::s_pScratchHeap->pUnk80 : nullptr;
        list.pGroup->AddNode(*pModel, false, &context);

        const ActorInfo& info = s_pPlacementManager->infos.get(group.range.typeIndex);
        if ((info.flags & ActorInfo::Flag_Unk20) == 0) continue;
        if (pModel->pAnim == nullptr || pModel->pAnim->list1Count < 1) continue;
        if (list.animatedCount >= PreActorList::AnimatedMax) continue;
        const u16 head = list.animatedCount++;
        list.animatedHeads[head] = static_cast<u16>(list.pGroup->headCount - 1);
    }
}

void PreActorRenderer::FinishList(u32 listIndex, s32 recordCount) {
    PreActorList& list = lists[listIndex];
    if (listCallback.IsSet()) {
        PreActorRecordSpan span;
        span.count = 0;
        span.pRecords = nullptr;
        if (recordCount >= 1 && list.records.data() != nullptr) {
            span.count = recordCount;
            span.pRecords = list.records.data();
        }
        listCallback.Invoke(&span);
    }

    nn::os::AtomicRef<u32> flags(flags600);
    u32 old = flags600;
    while ((old & (Flag600_Unk7 | Flag600_NoModels)) == Flag600_Unk7) {
        if (flags.compare_exchange_strong(old, old & ~(Flag600_Unk7 | Flag600_NoModels), nn::os::MemoryOrder_Relaxed)) {
            break;
        }
    }
    if ((old & Flag600_NoModels) == 0) {
        nn::os::LockMutex(&list.mutex);
        list.pGroup->Clear();
        RegisterModels(list);
        list.pGroup->SetScene(reinterpret_cast<const gsys::RenderPipeline*>(*gsys::s_pRmRoot->ppMainScene));
        nn::os::UnlockMutex(&list.mutex);
    }

    nn::os::LockMutex(&listMutex);
    filledList = static_cast<u8>(listIndex);
    nn::os::UnlockMutex(&listMutex);
}

}  // namespace game
