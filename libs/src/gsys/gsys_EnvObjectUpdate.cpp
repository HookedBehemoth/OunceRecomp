// The environment objects' update: the threads of the frame share the active objects.
#include "gsys/gsys_EnvObject.h"

#include "agl/agl_ViewFrustumCluster.h"

namespace gsys {

namespace {

// The views in use and their indices
struct UsedViews {
    EnvObjectView views[EnvObjectSet::MaxViews];
    s32 indices[EnvObjectSet::MaxViews];
    s32 count = 0;

    UsedViews(const sead::Buffer<EnvObjectSet::ViewSlot>& slots, u32 mask) {
        for (s32 i = 0; i < slots.size(); ++i) {
            if ((mask >> (i & 31) & 1) == 0) continue;
            views[count] = slots[i].view;
            indices[count] = i;
            count += 1;
        }
    }
};

}  // namespace

void EnvObjectSet::AddElement(EnvObject& object) {
    const EnvObjectElement element{};
    const EnvObjectBounds bounds{};
    EnvObjectBlockData data;
    data.pElement = &element;
    data.pBounds = &bounds;
    const s32 count = object.GetBlockData(data);
    if (count <= 0) return;

    const s32 index = elementCount;
    elementCount += count;
    if (index >= pElements->capacity) return;

    const u32 mask = object.GetClusterMask();
    pElements->elements[index] = *data.pElement;
    pBounds[index] = *data.pBounds;
    for (agl::ViewFrustumCluster* pCluster : clusters) {
        if ((pCluster->objectMask & mask) == 0) continue;
        pCluster->AddObject(0, static_cast<u32>(index), pBounds[index].sphere, pBounds[index].hasPosition != 0);
    }
}

bool EnvObjectSet::UpdateActive() {
    const bool isFirst = updateCalls++ == 0;
    if (!isFirst && NN_UTIL_HAS_ANY(state, EnvObjectSetState::OneThread)) return false;

    const UsedViews used(views, viewMask);
    const bool hasElements = pElements != nullptr && !NN_UTIL_HAS_ANY(state, EnvObjectSetState::KeepCount);

    s32 claim = updateClaims++;
    const s32 total = activeCount;
    if (claim < total) {
        s32 mine = 0;
        do {
            EnvObject& object = *ppActive[claim];
            object.Update();
            object.flagsFc = object.flagsFc & ~EnvObjectFlagFc::Unk5;
            if (hasElements && object.isEnabled == 1) AddElement(object);
            for (s32 i = 0; i < used.count; ++i) object.UpdateView(used.views[i], used.indices[i]);
            mine += 1;
            claim = updateClaims++;
        } while (claim < total);
        const s32 before = updatesDone;
        updatesDone += mine;
        if (before + mine != total) return false;
    } else if (claim != 0 || total != 0) {
        return false;
    }

    // The last thread
    requests = requests | EnvObjectSetRequest::Frame;
    if (hasElements) pElements->count = static_cast<u32>(elementCount);
    return true;
}

}  // namespace gsys
