#include "sead/sead_Singleton.h"

#include "sead/sead_Delegate1.h"
#include "sead/sead_Heap.h"

namespace sead {

void* NewSingleton(Heap* pHeap, usize objectSize, const unsigned char* pDisposerVirtuals, IDisposer*& pStaticDisposer) {
    constexpr s32 kAlignment = 8;
    constexpr s32 kCurrentHeapForNull = 3;
    void* const pObject = ::operator new(objectSize + kSingletonDisposerSize, pHeap, kAlignment);
    void* const pDisposer = static_cast<u8*>(pObject) + objectSize;
    ConstructDisposer(static_cast<IDisposer*>(pDisposer), pHeap, kCurrentHeapForNull);
    *static_cast<const void**>(pDisposer) = pDisposerVirtuals;
    pStaticDisposer = static_cast<IDisposer*>(pDisposer);
    return pObject;
}

}  // namespace sead
