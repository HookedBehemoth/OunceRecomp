#pragma once

#include "nn/types.h"

namespace sead {

class Heap;

/// The heap's free size (its virtual +0x80; not ported)
s64 GetFreeSize(const Heap& heap);
/// The thread's current heap (the heap manager's; not ported)
Heap* GetCurrentHeap();

}  // namespace sead
