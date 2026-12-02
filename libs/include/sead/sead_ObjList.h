#pragma once

#include <new>

#include "sead/sead_FreeList.h"
#include "sead/sead_OffsetList.h"

namespace sead {

/// A list of objects from a fixed pool (0x30 bytes)
template <typename T>
struct ObjList : OffsetList<T> {
    FreeList freeObjects;   // +0x18
    s32 capacity;           // +0x28

    /// A new object at the list's end; null when the pool is used up
    T* emplaceBack() {
        if (static_cast<s32>(this->count) >= capacity) return nullptr;
        T* pObject = new (freeObjects.get()) T;
        this->pushBack(pObject);
        return pObject;
    }

    void destroy(T* pObject) {
        this->erase(pObject);
        pObject->~T();
        freeObjects.put(pObject);
    }
};
static_assert(sizeof(ObjList<u64>) == 0x30);
static_assert(NN_OFFSETOF(ObjList<u64>, freeObjects) == 0x18);
static_assert(NN_OFFSETOF(ObjList<u64>, capacity) == 0x28);

}  // namespace sead
