#pragma once

// std::atomic and std::atomic_ref without <atomic> (5,700 lines in libc++, 8,400 in libstdc++, which 321 translation
// units read for a load or a fetch_add): the compiler's __atomic built-ins, which both standard libraries' own come
// down to, with the same memory orders, so the same code. The members are the standard's, named as it names them: a
// compare-exchange given one order fails with the order the standard derives from it (acquire for acq_rel, relaxed
// for release), and an order not given is seq_cst.
namespace nn::os {

enum MemoryOrder : int {
    MemoryOrder_Relaxed = __ATOMIC_RELAXED,
    MemoryOrder_Acquire = __ATOMIC_ACQUIRE,
    MemoryOrder_Release = __ATOMIC_RELEASE,
    MemoryOrder_AcqRel = __ATOMIC_ACQ_REL,
    MemoryOrder_SeqCst = __ATOMIC_SEQ_CST,
};

/// std::atomic_thread_fence
inline void AtomicThreadFence(MemoryOrder order) {
    __atomic_thread_fence(order);
}

namespace detail {

constexpr MemoryOrder FailureOrder(MemoryOrder order) {
    return order == MemoryOrder_AcqRel ? MemoryOrder_Acquire : order == MemoryOrder_Release ? MemoryOrder_Relaxed : order;
}

/// The operations on the object at pValue: AtomicRef's on any object, Atomic's on its own
template <class T>
struct AtomicOperations {
    static T Load(const T* pValue, MemoryOrder order) {
        T value;
        __atomic_load(pValue, &value, order);
        return value;
    }
    static void Store(T* pValue, T value, MemoryOrder order) { __atomic_store(pValue, &value, order); }
    static T Exchange(T* pValue, T value, MemoryOrder order) {
        T old;
        __atomic_exchange(pValue, &value, &old, order);
        return old;
    }
    static bool CompareExchange(T* pValue, T& expected, T desired, bool weak, MemoryOrder success, MemoryOrder failure) {
        return __atomic_compare_exchange(pValue, &expected, &desired, weak, success, failure);
    }
};

/// The members std::atomic and std::atomic_ref share, over Derived's pointer to the object (Derived::Get())
template <class Derived, class T>
class AtomicMembers {
public:
    T load(MemoryOrder order = MemoryOrder_SeqCst) const { return Ops::Load(Get(), order); }
    void store(T value, MemoryOrder order = MemoryOrder_SeqCst) const { Ops::Store(Get(), value, order); }
    T exchange(T value, MemoryOrder order = MemoryOrder_SeqCst) const { return Ops::Exchange(Get(), value, order); }
    bool compare_exchange_strong(T& expected, T desired, MemoryOrder success, MemoryOrder failure) const {
        return Ops::CompareExchange(Get(), expected, desired, false, success, failure);
    }
    bool compare_exchange_strong(T& expected, T desired, MemoryOrder order = MemoryOrder_SeqCst) const {
        return Ops::CompareExchange(Get(), expected, desired, false, order, FailureOrder(order));
    }
    bool compare_exchange_weak(T& expected, T desired, MemoryOrder success, MemoryOrder failure) const {
        return Ops::CompareExchange(Get(), expected, desired, true, success, failure);
    }
    bool compare_exchange_weak(T& expected, T desired, MemoryOrder order = MemoryOrder_SeqCst) const {
        return Ops::CompareExchange(Get(), expected, desired, true, order, FailureOrder(order));
    }

    // (of an integer only: a pointer's would add bytes)
    T fetch_add(T value, MemoryOrder order = MemoryOrder_SeqCst) const
        requires(__is_integral(T))
    {
        return __atomic_fetch_add(Get(), value, order);
    }
    T fetch_sub(T value, MemoryOrder order = MemoryOrder_SeqCst) const
        requires(__is_integral(T))
    {
        return __atomic_fetch_sub(Get(), value, order);
    }
    T fetch_and(T value, MemoryOrder order = MemoryOrder_SeqCst) const
        requires(__is_integral(T))
    {
        return __atomic_fetch_and(Get(), value, order);
    }
    T fetch_or(T value, MemoryOrder order = MemoryOrder_SeqCst) const
        requires(__is_integral(T))
    {
        return __atomic_fetch_or(Get(), value, order);
    }
    // (of an enum of flags: on its underlying integer)
    T fetch_and(T value, MemoryOrder order = MemoryOrder_SeqCst) const
        requires(__is_enum(T))
    {
        using U = __underlying_type(T);
        return static_cast<T>(__atomic_fetch_and(reinterpret_cast<U*>(Get()), static_cast<U>(value), order));
    }
    T fetch_or(T value, MemoryOrder order = MemoryOrder_SeqCst) const
        requires(__is_enum(T))
    {
        using U = __underlying_type(T);
        return static_cast<T>(__atomic_fetch_or(reinterpret_cast<U*>(Get()), static_cast<U>(value), order));
    }

    // (the operators of an integer: the new value, as the standard's)
    T operator++() const
        requires(__is_integral(T))
    {
        return fetch_add(T(1)) + T(1);
    }
    T operator++(int) const
        requires(__is_integral(T))
    {
        return fetch_add(T(1));
    }
    T operator--() const
        requires(__is_integral(T))
    {
        return fetch_sub(T(1)) - T(1);
    }
    T operator--(int) const
        requires(__is_integral(T))
    {
        return fetch_sub(T(1));
    }
    T operator+=(T value) const
        requires(__is_integral(T))
    {
        return fetch_add(value) + value;
    }
    T operator-=(T value) const
        requires(__is_integral(T))
    {
        return fetch_sub(value) - value;
    }
    T operator&=(T value) const
        requires(__is_integral(T))
    {
        return fetch_and(value) & value;
    }
    T operator|=(T value) const
        requires(__is_integral(T))
    {
        return fetch_or(value) | value;
    }

    operator T() const { return load(); }

private:
    using Ops = AtomicOperations<T>;
    T* Get() const { return static_cast<const Derived*>(this)->Get(); }
};

/// std::atomic's alignment: a power-of-two size up to 16 bytes aligned to its size
template <class T>
constexpr unsigned long AtomicAlignment =
    sizeof(T) <= 16 && (sizeof(T) & (sizeof(T) - 1)) == 0 && sizeof(T) > alignof(T) ? sizeof(T) : alignof(T);

}  // namespace detail

/// std::atomic_ref: atomic operations on an object that is not an Atomic (often the engine's own field)
template <class T>
class AtomicRef : public detail::AtomicMembers<AtomicRef<T>, T> {
public:
    explicit AtomicRef(T& value) : m_pValue(&value) {}

    T* Get() const { return m_pValue; }
    using detail::AtomicMembers<AtomicRef<T>, T>::operator T;
    T operator=(T value) const {
        this->store(value);
        return value;
    }

private:
    T* m_pValue;
};

/// std::atomic: an object of T only ever reached atomically; value-initialized as std::atomic is since C++20
template <class T>
class Atomic : public detail::AtomicMembers<Atomic<T>, T> {
public:
    constexpr Atomic() : m_Value() {}
    constexpr Atomic(T value) : m_Value(value) {}
    Atomic(const Atomic&) = delete;
    Atomic& operator=(const Atomic&) = delete;

    T* Get() const { return const_cast<T*>(&m_Value); }
    using detail::AtomicMembers<Atomic<T>, T>::operator T;
    T operator=(T value) {
        this->store(value);
        return value;
    }

private:
    alignas(detail::AtomicAlignment<T>) T m_Value;
};

}  // namespace nn::os
