// The lookup of an environment object's name in a list.
#include "gsys/gsys_EnvObject.h"

namespace gsys {

s32 EnvObjectNameRef::FindIndex() const {
    const s32 count = GetNameCount();
    for (s32 i = 0; i < count; ++i) {
        if (name.isEqual(GetName(i))) return i;
    }
    return Index_NotFound;
}

void EnvObjectNameRef::Resolve() {
    if (pList == nullptr) return;
    name.terminate();
    if (name.isEmpty()) {
        index = Index_None;
    } else {
        index = Index_NotFound;
        index = FindIndex();
    }
    if (pListener != nullptr) pListener->OnResolved(*this);
}

}  // namespace gsys
