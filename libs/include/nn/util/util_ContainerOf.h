#pragma once

#include "nn/types.h"

namespace nn::util {

namespace detail {
template <typename X>
struct ContainerOfIdentity {
    using Type = X;
};
}  // namespace detail

/// The byte offset of a member in its class (a pointer to member: NN_OFFSETOF takes the member's name)
template <typename T, typename M>
inline isize OffsetOfMember(M T::*member) {
    alignas(T) u8 storage[sizeof(T)];
    const T* const pDummy = reinterpret_cast<const T*>(storage);
    return reinterpret_cast<const u8*>(&(pDummy->*member)) - storage;
}

/// The object a member is in, from the member's address (the one conversion of a member's address to its object's).
/// T may be named for a member of a base class (ContainerOf<Derived>(p, &Derived::baseMember))
template <typename T, typename M>
inline T* ContainerOf(M* pMember, typename detail::ContainerOfIdentity<M>::Type T::*member) {
    return reinterpret_cast<T*>(reinterpret_cast<u8*>(pMember) - OffsetOfMember(member));
}
template <typename T, typename M>
inline const T* ContainerOf(const M* pMember, typename detail::ContainerOfIdentity<M>::Type T::*member) {
    return reinterpret_cast<const T*>(reinterpret_cast<const u8*>(pMember) - OffsetOfMember(member));
}

}  // namespace nn::util
