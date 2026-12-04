#pragma once

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "nn/types.h"

namespace engine {

/// A function object of the game's: calls an object's function. The empty classes have no object
struct FunctionObject {
    const void* pVirtuals = nullptr;
    const void* pObject = nullptr;     // +0x08
    const void* pFunction = nullptr;   // +0x10
    u64 adjustment = 0;                // +0x18: in halves of a byte; bit 0: pFunction is a place in the object's virtual table

    static const FunctionObject& Get(const void* pFunctionObject) { return *static_cast<const FunctionObject*>(pFunctionObject); }
    /// Whether it calls that function of the game
    bool Calls(const void* pCode) const { return pObject != nullptr && pFunction == pCode && adjustment == 0; }
};
static_assert(sizeof(FunctionObject) == 0x20);

/// Whether the function object calls something (it is not of an empty class)
inline bool IsBound(const void* pFunctionObject) {
    constexpr usize kVirtual_IsBound = 0x10 / 8;
    const Addresses& addresses = GetAddresses();
    const void* pCode = GetVirtual(pFunctionObject, kVirtual_IsBound);
    return pCode != addresses.pNotBoundA && pCode != addresses.pNotBoundB && pCode != addresses.pNotBoundC;
}

/// Calls it, when libs does not know what it calls (the functions that do nothing are left out)
inline void Invoke(const void* pFunctionObject, const void* pArgument) {
    constexpr usize kVirtual_Invoke = 0;
    if (!IsBound(pFunctionObject)) return;
    const Addresses& addresses = GetAddresses();
    const FunctionObject& function = FunctionObject::Get(pFunctionObject);
    for (const void* pCode : {addresses.pObserverNothing, addresses.pVfxNothingA, addresses.pVfxNothingB}) {
        if (function.Calls(pCode)) return;
    }
    engine::CallVirtual<void>("delegate_invoke", kVirtual_Invoke, pFunctionObject, pArgument);
}

}  // namespace engine
