// The environment object set's frame start, an object's enabling.
#include "gsys/gsys_EnvObject.h"

namespace gsys {

void EnvObject::Enable() {
    if ((isEnabled & 1) != 0) return;
    isEnabled = 1;
    pSet->state = pSet->state | EnvObjectSetState::ListChanged;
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
    for (EnvObjectNameRef* pRef : names) pRef->Resolve();
    nameFlags = nameFlags & ~EnvObjectSetNameFlag::Waiting;
    nn::os::UnlockMutex(&nameMutex);
}

void EnvObjectSet::BeginFrame() {
    if (NN_UTIL_HAS_ANY(requests, EnvObjectSetRequest::Frame)) {
        requests = requests & ~EnvObjectSetRequest::Frame;
        state = state | EnvObjectSetState::Requested;
    } else {
        state = state & ~EnvObjectSetState::Requested;
    }
    if (NN_UTIL_HAS_ANY(state, EnvObjectSetState::ListChanged)) {
        ListActiveObjects();
        state = state & ~EnvObjectSetState::ListChanged;
    }
    updatesDone = 0;
    updateClaims = 0;
    updateCalls = 0;
    elementCount = 0;
    if (pElements != nullptr && !NN_UTIL_HAS_ANY(state, EnvObjectSetState::KeepCount)) pElements->count = 0;
    if (NN_UTIL_HAS_ANY(nameFlags, EnvObjectSetNameFlag::Waiting)) ResolveNames();
}

}  // namespace gsys
