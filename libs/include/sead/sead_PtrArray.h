#pragma once

#include "nn/types.h"

namespace sead {

/// Fixed-capacity array of pointers (mPtrNum, mPtrNumMax, mPtrs, 0x10 bytes).
template <typename T>
struct PtrArray {
    s32 mPtrNum;
    s32 mPtrNumMax;
    T** mPtrs;

    s32 size() const { return mPtrNum; }
    s32 capacity() const { return mPtrNumMax; }
    bool empty() const { return mPtrNum <= 0; }
    bool isFull() const { return mPtrNum >= mPtrNumMax; }

    T** data() { return mPtrs; }
    T* const* data() const { return mPtrs; }

    void setBuffer(s32 maxNum, T** buffer) {
        mPtrNum = 0;
        mPtrNumMax = maxNum;
        mPtrs = buffer;
    }

    void clear() { mPtrNum = 0; }

    bool pushBack(T* ptr) {
        if (mPtrNum >= mPtrNumMax) return false;
        mPtrs[mPtrNum++] = ptr;
        return true;
    }

    T*& operator[](s32 index) { return mPtrs[index]; }
    T* operator[](s32 index) const { return mPtrs[index]; }

    T* at(s32 index) const { return (static_cast<u32>(index) < static_cast<u32>(mPtrNum)) ? mPtrs[index] : nullptr; }
    T* front() const { return mPtrs[0]; }
    T* back() const { return mPtrs[mPtrNum - 1]; }

    T** begin() { return mPtrs; }
    T** end() { return mPtrs + mPtrNum; }
    T* const* begin() const { return mPtrs; }
    T* const* end() const { return mPtrs + mPtrNum; }
};

static_assert(sizeof(PtrArray<void>) == 0x10);
static_assert(NN_OFFSETOF(PtrArray<void>, mPtrNum) == 0x00);
static_assert(NN_OFFSETOF(PtrArray<void>, mPtrNumMax) == 0x04);
static_assert(NN_OFFSETOF(PtrArray<void>, mPtrs) == 0x08);

}  // namespace sead
