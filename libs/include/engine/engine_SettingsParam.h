#pragma once

#include "agl/agl_Parameter.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"

namespace engine {

/// The first of a parameter object and its parents that has the value itself, else the last; the parents are of the
/// class whose type object is `type` (its table: the parameters', pSettingsTypeVtable)
template <typename T>
const T& FindOwner(const T& param, u8 T::*pOwn, const void*& type) {
    const T* pOwner = &param;
    while ((pOwner->*pOwn & agl::utl::kOwnParameterValue) == 0) {
        const agl::utl::ParameterNodeLink* pLink = pOwner->hasParent != 0 ? pOwner->pParentLink : nullptr;
        if (pLink == nullptr || pLink->generation != pOwner->linkGeneration || pLink->pObject == nullptr) break;
        const void* pParent = agl::utl::ParameterObjHeader::Of(pLink->pObject).Cast(MakeTypeObject(type, pSettingsTypeVtable));
        if (pParent == nullptr) break;
        pOwner = static_cast<const T*>(pParent);
    }
    return *pOwner;
}

}  // namespace engine
