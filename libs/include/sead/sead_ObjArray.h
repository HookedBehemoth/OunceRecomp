#pragma once

#include "sead/sead_FreeList.h"
#include "sead/sead_PtrArray.h"

namespace sead {

/// Fixed-capacity array of objects backed by a PtrArray and intrusive FreeList (0x20 bytes).
template <typename T>
struct ObjArray {
    PtrArray<T> mPtrs;
    FreeList mFreeList;

    s32 size() const { return mPtrs.size(); }
    s32 capacity() const { return mPtrs.capacity(); }
    bool empty() const { return mPtrs.empty(); }
    bool isFull() const { return mPtrs.isFull(); }

    void reset() {
        mPtrs.setBuffer(0, nullptr);
        mFreeList.reset();
    }

    void setBuffer(s32 maxNum, T** ptrBuf, T* objBuf) {
        mPtrs.setBuffer(maxNum, ptrBuf);
        mFreeList.setWork(objBuf, static_cast<s32>(sizeof(T)), maxNum);
    }

    /// Acquires an uninitialized slot from the free list if capacity remains.
    T* alloc() {
        if (mPtrs.isFull()) return nullptr;
        return static_cast<T*>(mFreeList.get());
    }

    bool pushBack(T* obj) { return mPtrs.pushBack(obj); }

    /// Returns all active objects to the free list and clears the array.
    void clear() {
        for (T* obj : mPtrs) {
            mFreeList.put(obj);
        }
        mPtrs.clear();
    }

    T*& operator[](s32 index) { return mPtrs[index]; }
    T* operator[](s32 index) const { return mPtrs[index]; }

    T** begin() { return mPtrs.begin(); }
    T** end() { return mPtrs.end(); }
    T* const* begin() const { return mPtrs.begin(); }
    T* const* end() const { return mPtrs.end(); }
};

static_assert(sizeof(ObjArray<void*>) == 0x20);
static_assert(NN_OFFSETOF(ObjArray<void*>, mPtrs) == 0x00);
static_assert(NN_OFFSETOF(ObjArray<void*>, mFreeList) == 0x10);

}  // namespace sead
