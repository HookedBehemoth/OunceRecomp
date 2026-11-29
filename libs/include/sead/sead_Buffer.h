#pragma once

#include "nn/types.h"

namespace sead {

/// Non-owning typed view over a contiguous array (mSize + mBuffer, 0x10 bytes).
template <typename T>
struct Buffer {
    s32 mSize;
    u32 mPad;
    T* mBuffer;

    s32 size() const { return mSize; }
    bool empty() const { return mSize <= 0; }
    T* data() { return mBuffer; }
    const T* data() const { return mBuffer; }

    void setBuffer(s32 size, T* buffer) {
        mSize = size;
        mBuffer = buffer;
    }

    T& operator[](s32 index) { return mBuffer[index]; }
    const T& operator[](s32 index) const { return mBuffer[index]; }

    T* at(s32 index) { return (static_cast<u32>(index) < static_cast<u32>(mSize)) ? &mBuffer[index] : nullptr; }
    const T* at(s32 index) const {
        return (static_cast<u32>(index) < static_cast<u32>(mSize)) ? &mBuffer[index] : nullptr;
    }

    T* begin() { return mBuffer; }
    T* end() { return mBuffer + mSize; }
    const T* begin() const { return mBuffer; }
    const T* end() const { return mBuffer + mSize; }
};

static_assert(sizeof(Buffer<void*>) == 0x10);
static_assert(NN_OFFSETOF(Buffer<void*>, mSize) == 0x00);
static_assert(NN_OFFSETOF(Buffer<void*>, mBuffer) == 0x08);

}  // namespace sead
