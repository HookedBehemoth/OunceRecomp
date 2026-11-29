#pragma once

#include "nn/types.h"

namespace sead {

/// Intrusive singly-linked free list backed by a contiguous work block (0x10 bytes).
struct FreeList {
    void* mFree;
    void* mWork;

    void reset() {
        mFree = nullptr;
        mWork = nullptr;
    }

    void setWork(void* work, s32 elementSize, s32 count) {
        mWork = work;
        if (work == nullptr || count <= 0) {
            mFree = nullptr;
            return;
        }
        auto* bytes = static_cast<u8*>(work);
        mFree = bytes;
        for (s32 i = 0; i + 1 < count; ++i) {
            void* next = bytes + static_cast<u64>(i + 1) * static_cast<u64>(elementSize);
            *reinterpret_cast<void**>(bytes + static_cast<u64>(i) * static_cast<u64>(elementSize)) = next;
        }
        *reinterpret_cast<void**>(bytes + static_cast<u64>(count - 1) * static_cast<u64>(elementSize)) = nullptr;
    }

    void* get() {
        void* item = mFree;
        if (item != nullptr) {
            mFree = *reinterpret_cast<void**>(item);
        }
        return item;
    }

    void put(void* item) {
        *reinterpret_cast<void**>(item) = mFree;
        mFree = item;
    }
};

static_assert(sizeof(FreeList) == 0x10);
static_assert(NN_OFFSETOF(FreeList, mFree) == 0x00);
static_assert(NN_OFFSETOF(FreeList, mWork) == 0x08);

}  // namespace sead
