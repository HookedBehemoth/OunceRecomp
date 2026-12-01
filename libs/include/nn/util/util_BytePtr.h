#pragma once

#include "nn/types.h"

namespace nn::util {

/// A pointer moved in bytes: the walk over interleaved data (vertex buffers, uniform blocks laid out by offsets read
/// from resources) whose element offsets and strides are byte counts.
class BytePtr {
public:
    BytePtr() = default;
    explicit BytePtr(void* p) : m_Ptr(p) {}
    BytePtr(void* p, isize offset) : m_Ptr(p) { Advance(offset); }

    BytePtr& Advance(isize offset) {
        m_Ptr = static_cast<u8*>(m_Ptr) + offset;
        return *this;
    }

    void* Get() const { return m_Ptr; }

    template <typename T>
    T* Get() const {
        return static_cast<T*>(m_Ptr);
    }

private:
    void* m_Ptr = nullptr;
};

class ConstBytePtr {
public:
    ConstBytePtr() = default;
    explicit ConstBytePtr(const void* p) : m_Ptr(p) {}
    ConstBytePtr(const void* p, isize offset) : m_Ptr(p) { Advance(offset); }

    ConstBytePtr& Advance(isize offset) {
        m_Ptr = static_cast<const u8*>(m_Ptr) + offset;
        return *this;
    }

    const void* Get() const { return m_Ptr; }

    template <typename T>
    const T* Get() const {
        return static_cast<const T*>(m_Ptr);
    }

private:
    const void* m_Ptr = nullptr;
};

}  // namespace nn::util
