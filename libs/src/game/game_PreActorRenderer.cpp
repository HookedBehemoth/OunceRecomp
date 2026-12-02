// The pre-actors' renderer (actor_preactor_render_update): the collected placements sorted and grouped by type
#include "game/game_PreActorRenderer.h"

#include <algorithm>
#include <functional>

namespace game {

void PreActorRenderer::SortSlots() {
    std::sort(ppSlots, ppSlots + slotCount, [](const ActorSlot* pA, const ActorSlot* pB) {
        const u32 typeA = pA->pInfo->typeIndex;
        const u32 typeB = pB->pInfo->typeIndex;
        return typeA != typeB ? typeA > typeB : std::greater<const ActorSlot*>()(pA, pB);
    });
}

void PreActorRenderer::GroupSlots() {
    for (s32 i = 0; i < groupCount; ++i) {
        ppGroups[i]->pNextFree = pFreeGroups;
        pFreeGroups = ppGroups[i];
    }
    groupCount = 0;
    if (slotCount == 0) return;

    u32 typeIndex = ppSlots[0]->pInfo->typeIndex;
    s32 first = 0;
    bool hasParents = false;
    s32 parentsBefore = 0;
    s32 parents = 0;
    for (s32 i = 0; i < slotCount; ++i) {
        const ActorSlot& slot = *ppSlots[i];
        if (slot.pInfo->typeIndex != typeIndex) {
            AddGroup(typeIndex, first, i - first, hasParents, parentsBefore);
            typeIndex = slot.pInfo->typeIndex;
            first = i;
            hasParents = false;
            parentsBefore = parents;
        }
        if (slot.parentIndex != -1) {
            hasParents = true;
            ++parents;
        }
    }
    AddGroup(typeIndex, first, slotCount - first, hasParents, parentsBefore);
}

void PreActorRenderer::AddGroup(u32 typeIndex, s32 first, s32 count, bool hasParents, s32 parentsBefore) {
    PreActorGroup* pGroup = pFreeGroups;
    pFreeGroups = pGroup->pNextFree;
    if (groupCount < groupCapacity) ppGroups[groupCount++] = pGroup;
    pGroup->range.typeIndex = static_cast<u16>(typeIndex);
    pGroup->range.first = static_cast<u16>(first);
    pGroup->range.countAndFlags = static_cast<u16>((count & PreActorGroup::CountMask) |
                                             (hasParents ? PreActorGroup::Flag_HasParents : 0));
    pGroup->range.parentsBefore = static_cast<u16>(parentsBefore);
}

}  // namespace game
