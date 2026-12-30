#pragma once

#include <initializer_list>

#include "engine/engine_Boundary.h"
#include "engine/engine_Calls.h"
#include "nn/types.h"

namespace engine {

/// The dummy function object classes' tests, each its own class's (isNoDummy, +0x10, which returns false there): whether
/// the slot holds it
struct GUEST_CLASS(vt_delegate_dummy_a) DummyFunctionA {
    GUEST_VIRTUAL_IS(0x10, sead_delegate_dummy_is_no_dummy_a) bool IsDummyA() const;
};
struct GUEST_CLASS(vt_delegate_dummy_b) DummyFunctionB {
    GUEST_VIRTUAL_IS(0x10, sead_delegate_dummy_is_no_dummy_b) bool IsDummyB() const;
};
struct GUEST_CLASS(vt_delegate_dummy_c) DummyFunctionC {
    GUEST_VIRTUAL_IS(0x10, sead_delegate_dummy_is_no_dummy_c) bool IsDummyC() const;
};

/// A function object of the game's (a sead delegate): calls an object's function. The dummy classes have no object
struct GUEST_CLASS(vt_delegate_dummy_a, vt_delegate_dummy_b, vt_delegate_dummy_c, vt_delegate_a, vt_delegate_b, vt_delegate_c,
                   vt_delegate_d) NN_EMPTY_BASES FunctionObject : DummyFunctionA, DummyFunctionB, DummyFunctionC {
    const void* pVirtuals = nullptr;
    const void* pObject = nullptr;     // +0x08
    const void* pFunction = nullptr;   // +0x10
    u64 adjustment = 0;                // +0x18: in halves of a byte; bit 0: pFunction is a place in the object's virtual table

    static const FunctionObject& Get(const void* pFunctionObject) { return *static_cast<const FunctionObject*>(pFunctionObject); }
    /// Whether it calls that function of the game
    bool Calls(const void* pCode) const { return pObject != nullptr && pFunction == pCode && adjustment == 0; }

    /// Calls its function with the argument (+0x0)
    GUEST_VIRTUAL(0x0) void Call(const void* pArgument) const;
    /// Whether it calls something (it is of none of the dummy classes)
    bool IsBound() const { return !IsDummyA() && !IsDummyB() && !IsDummyC(); }
};
static_assert(sizeof(FunctionObject) == 0x20);

/// Calls it through the game's code when the function is not one libs knows (the functions that do nothing are left out)
inline void Invoke(const void* pFunctionObject, const void* pArgument) {
    const FunctionObject& function = FunctionObject::Get(pFunctionObject);
    if (!function.IsBound()) return;
    for (const void* pCode : {addresses.pObserverNothing, addresses.pVfxNothingA, addresses.pVfxNothingB}) {
        if (function.Calls(pCode)) return;
    }
    function.Call(pArgument);
}

}  // namespace engine
