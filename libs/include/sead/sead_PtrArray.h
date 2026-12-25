#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace sead {

class Heap;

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
    /// Room for maxNum pointers from the heap (null: the thread's current heap), empty (AllocPtrArrayBuffer)
    void allocBuffer(s32 maxNum, Heap* pHeap, s32 alignment);

    bool pushBack(T* ptr) {
        if (mPtrNum >= mPtrNumMax) return false;
        mPtrs[mPtrNum++] = ptr;
        return true;
    }

    /// The pointer at a place taken out, those after it moved up
    void erase(s32 index) {
        --mPtrNum;
        for (s32 i = index; i < mPtrNum; ++i) mPtrs[i] = mPtrs[i + 1];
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

/// The heap sort (1-based) of a pointer array. order(a, b) < 0: a sorts before b. An unordered pair (a NaN
/// key) neither takes the right child nor stops the sift, as the engine's compares.
template <class T, class Order>
void HeapSort(T** ppItems, s32 count, Order order) {
    T** heap = ppItems - 1;
    auto sift = [&](s32 at, T* item, s32 size) {
        for (s32 child = at * 2; child <= size; child = at * 2) {
            if (child < size && order(heap[child], heap[child + 1]) < 0) child++;
            if (order(item, heap[child]) >= 0) break;
            heap[at] = heap[child];
            at = child;
        }
        heap[at] = item;
    };
    for (s32 i = count / 2; i > 0; i--) sift(i, heap[i], count);
    for (s32 size = count - 1; size >= 1; size--) {
        T* last = heap[size + 1];
        heap[size + 1] = heap[1];
        sift(1, last, size);
    }
}

/// The array's room for the count of pointers from the heap (null: the thread's current heap), empty; nothing when the
/// count is not positive or the heap is full (sead_ptr_array_alloc)
GUEST_CALL(sead_ptr_array_alloc) void AllocPtrArrayBuffer(PtrArray<void>* pArray, s32 count, Heap* pHeap, s32 alignment);

template <typename T>
void PtrArray<T>::allocBuffer(s32 maxNum, Heap* pHeap, s32 alignment) {
    AllocPtrArrayBuffer(reinterpret_cast<PtrArray<void>*>(this), maxNum, pHeap, alignment);
}

}  // namespace sead
