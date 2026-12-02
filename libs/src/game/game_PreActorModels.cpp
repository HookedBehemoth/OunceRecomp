// The pre-actors' models: the types' models in the list's group
#include <atomic>

#include "game/game_PreActorRenderer.h"
#include "gsys/gsys_ModelGroup.h"
#include "gsys/gsys_ShapeCull.h"

namespace game {

void PreActorRenderer::RegisterModels(PreActorList& list, const PreActorListContext& context,
                                      const sead::Buffer<ActorInfo>& infos, u32& nextGroupId) {
    list.animatedCount = 0;
    for (s32 i = 0; i < groupCount; ++i) {
        const PreActorGroup& group = *ppGroups[i];
        if ((group.range.countAndFlags & PreActorGroup::Flag_ModelReady) == 0) continue;
        const gsys::ModelUnit* pReady = context.types.get(group.range.typeIndex).GetReadyUnit(context.loaders);
        if (pReady == nullptr) continue;
        gsys::ModelUnit& model = const_cast<gsys::ModelUnit&>(*pReady);
        list.pGroup->AddNode(model, false, nextGroupId);

        if ((infos.get(group.range.typeIndex).flags & ActorInfo::Flag_Unk20) == 0) continue;
        if (model.pAnim == nullptr || model.pAnim->list1Count < 1) continue;
        if (list.animatedCount >= PreActorList::AnimatedMax) continue;
        list.animatedHeads[list.animatedCount++] = static_cast<u16>(list.pGroup->headCount - 1);
    }
}

void PreActorRenderer::FinishList(u32 listIndex, s32 recordCount, const PreActorListContext& context,
                                  const sead::Buffer<ActorInfo>& infos, const gsys::RenderPipeline* pScene,
                                  u32& nextGroupId) {
    PreActorList& list = lists[listIndex];
    if (listCallback.IsSet()) {
        const bool hasRecords = recordCount >= 1 && list.records.data() != nullptr;
        listCallback.Invoke(hasRecords ? list.records.data() : nullptr, hasRecords ? recordCount : 0);
    }

    std::atomic_ref<u32> flags(flags600);
    u32 old = flags.load();
    while ((old & (Flag600_Unk7 | Flag600_NoModels)) == Flag600_Unk7) {
        if (flags.compare_exchange_weak(old, old & ~(Flag600_Unk7 | Flag600_NoModels))) break;
    }
    if ((old & Flag600_NoModels) == 0) {
        nn::os::LockMutex(&list.mutex);
        list.pGroup->Clear();
        RegisterModels(list, context, infos, nextGroupId);
        list.pGroup->SetScene(pScene);
        nn::os::UnlockMutex(&list.mutex);
    }

    nn::os::LockMutex(&listMutex);
    filledList = static_cast<u8>(listIndex);
    nn::os::UnlockMutex(&listMutex);
}

}  // namespace game
