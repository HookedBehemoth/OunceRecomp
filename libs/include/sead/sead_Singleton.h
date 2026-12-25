#pragma once

#include "nn/types.h"

namespace sead {

class Heap;
struct IDisposer;

/// The bytes at a singleton's end that its disposer takes (sead's SEAD_SINGLETON_DISPOSER: a sead::IDisposer of the class's
/// own, which destroys the instance with its heap)
constexpr usize kSingletonDisposerSize = 0x20;

/// The memory of a singleton that is not made yet, objectSize bytes and its disposer, from the heap (null: the thread's
/// current heap), and the disposer constructed in it: of the class's table (the image's), kept in pStaticDisposer. The
/// caller constructs the object at its start and sets the instance (sead's createInstance, inlined in each class's)
void* NewSingleton(Heap* pHeap, usize objectSize, const unsigned char* pDisposerVirtuals, IDisposer*& pStaticDisposer);

}  // namespace sead

/// What the image has of a singleton's class besides its instance: the static disposer, the disposer's table and the
/// class's own table (their addresses: image_symbols.h)
#define SEAD_SINGLETON_IMAGE(name)                                                     \
    __attribute__((weak)) extern sead::IDisposer* s_p##name##Disposer;                 \
    __attribute__((weak)) extern const unsigned char s_##name##DisposerVirtuals[];     \
    __attribute__((weak)) extern const unsigned char s_##name##Virtuals[]
