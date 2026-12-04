#pragma once

#include "agl/agl_Parameter.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"

namespace engine {

/// The first of a parameter object and its parents that has the value itself, else the last; the parents are of the
/// class whose type object is pType
template <typename T>
const T& FindOwner(const T& param, u8 T::*pOwn, void* pType) {
    const T* pOwner = &param;
    while ((pOwner->*pOwn & agl::utl::kOwnParameterValue) == 0) {
        const agl::utl::ParameterNodeLink* pLink = pOwner->hasParent != 0 ? pOwner->pParentLink : nullptr;
        if (pLink == nullptr || pLink->generation != pOwner->linkGeneration || pLink->pObject == nullptr) break;
        // (a type object is made at its first use; it is only its table of virtual functions)
        *static_cast<void**>(pType) = static_cast<u8*>(GetAddresses().pSettingsTypeVtable) + agl::kVirtualTableHeader;
        constexpr usize kVirtual_Cast = 0;
        void* pTarget = const_cast<void*>(pLink->pObject);
        const void* pParent = engine::CallVirtual<void*>("settings_cast", kVirtual_Cast, pTarget, pType);
        if (pParent == nullptr) break;
        pOwner = static_cast<const T*>(pParent);
    }
    return *pOwner;
}

}  // namespace engine
