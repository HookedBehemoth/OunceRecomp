// The environment object set's frame start, an object's enabling.
#include "gsys/gsys_EnvObject.h"

namespace gsys {

void EnvObject::Enable() {
    if ((isEnabled & 1) != 0) return;
    isEnabled = 1;
    pSet->state |= EnvObjectSet::State_ListChanged;
}

void EnvObjectSet::ListActiveObjects() {
    activeCount = 0;
    for (s32 i = 0; i < objectCount; ++i) {
        EnvObject* pObject = ppObjects[i];
        if (pObject->isEnabled != 1 || activeCount >= activeCapacity) continue;
        ppActive[activeCount] = pObject;
        activeCount += 1;
    }
}

void EnvObjectSet::ResolveNames() {
    nn::os::LockMutex(&nameMutex);
    for (EnvObjectNameNode* pNode = names.pNext; pNode != &names; pNode = pNode->pNext) {
        reinterpret_cast<EnvObjectNameRef*>(reinterpret_cast<u8*>(pNode) - nameNodeOffset)->Resolve();
    }
    nameFlags &= static_cast<u16>(~Names_Waiting);
    nn::os::UnlockMutex(&nameMutex);
}

void EnvObjectSet::BeginFrame() {
    if ((requests & Request_Frame) != 0) {
        requests &= static_cast<u8>(~Request_Frame);
        state |= State_Requested;
    } else {
        state &= ~State_Requested;
    }
    if ((state & State_ListChanged) != 0) {
        ListActiveObjects();
        state &= ~State_ListChanged;
    }
    updatesDone = 0;
    updateClaims = 0;
    updateCalls = 0;
    elementCount = 0;
    if (pElements != nullptr && (state & State_KeepCount) == 0) pElements->count = 0;
    if ((nameFlags & Names_Waiting) != 0) ResolveNames();
}

}  // namespace gsys
