#pragma once

#include <cstddef>
#include <new>

#include "nn/types.h"

namespace sead {

class Heap;

}  // namespace sead

/// sead's heap allocation (not ported)
void* operator new(std::size_t size, sead::Heap* pHeap, s32 alignment);
/// The same for an array, null when the heap is full
void* operator new[](std::size_t size, sead::Heap* pHeap, s32 alignment, const std::nothrow_t&) noexcept;

namespace sead {

/// A callable with one argument (sead's delegate interface)
template <typename A>
class IDelegate1 {
public:
    virtual void invoke(A a) = 0;
    virtual IDelegate1* clone(Heap* pHeap) const = 0;
    /// Whether this is a real delegate (not the empty one an AnyDelegate1 starts with)
    virtual bool isNoDummy() const = 0;
};

/// A member function of an object as an IDelegate1
template <typename T, typename A>
class Delegate1 : public IDelegate1<A> {
public:
    using Method = void (T::*)(A);

    Delegate1(T* pObject, Method method) : mObject(pObject), mMethod(method) {}

    void invoke(A a) override {
        if (mObject && mMethod) (mObject->*mMethod)(a);
    }
    IDelegate1<A>* clone(Heap* pHeap) const override { return new (pHeap, 8) Delegate1(*this); }
    bool isNoDummy() const override { return true; }

private:
    T* mObject;
    Method mMethod;
};

/// The empty delegate: does nothing
template <typename A>
class DummyDelegate1 : public IDelegate1<A> {
public:
    void invoke(A) override {}
    IDelegate1<A>* clone(Heap*) const override { return nullptr; }
    bool isNoDummy() const override { return false; }
};

/// Room for one delegate held by value (0x20 bytes): the empty one until bound. Copies are byte copies, the held
/// delegate's class with them.
template <typename A>
class AnyDelegate1 {
public:
    AnyDelegate1() : mStorage{} { new (mStorage) DummyDelegate1<A>(); }

    template <typename T>
    void bind(T* pObject, void (T::*method)(A)) {
        static_assert(sizeof(Delegate1<T, A>) <= sizeof(mStorage));
        new (mStorage) Delegate1<T, A>(pObject, method);
    }

    IDelegate1<A>& get() { return *std::launder(reinterpret_cast<IDelegate1<A>*>(mStorage)); }
    const IDelegate1<A>& get() const { return *std::launder(reinterpret_cast<const IDelegate1<A>*>(mStorage)); }

    void invoke(A a) { get().invoke(a); }
    bool isNoDummy() const { return get().isNoDummy(); }

private:
    alignas(8) u8 mStorage[0x20];
};

}  // namespace sead
