#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace sead {

/// A member function pointer of the game's as sead's delegates hold one (the Itanium C++ ABI's, 0x10 bytes): the
/// function's code, or for a virtual function its offset in the object's table; the adjustment's bit 0 says which,
/// the rest is the bytes added to the object it is called on
struct MemberFunction {
    u64 function = 0;    // +0x00
    s64 adjustment = 0;  // +0x08

    bool IsVirtual() const { return (adjustment & 1) != 0; }
    /// No function (a null pointer to member: code 0 and not virtual)
    bool IsNull() const { return function == 0 && !IsVirtual(); }

    /// The object the function is called on: the delegate's object with the adjustment added
    template <typename T>
    u8* GetThis(T* pObject) const {
        return reinterpret_cast<u8*>(pObject) + (adjustment >> 1);
    }
    template <typename T>
    const u8* GetThis(const T* pObject) const {
        return reinterpret_cast<const u8*>(pObject) + (adjustment >> 1);
    }

    /// The code called on that object (GetThis's): a virtual function's read from its table
    engine::GuestCode GetCode(const u8* pThis) const {
        if (!IsVirtual()) return static_cast<engine::GuestCode>(function);
        const u64* pTable = *reinterpret_cast<const u64* const*>(pThis);
        return static_cast<engine::GuestCode>(pTable[function / sizeof(u64)]);
    }
};
static_assert(sizeof(MemberFunction) == 0x10);

}  // namespace sead
