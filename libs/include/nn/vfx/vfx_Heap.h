#pragma once

#include "nn/types.h"
#include "nn/vfx/vfx_LinearAllocator.h"

namespace nn::vfx {

/// A heap's own interface (the engine's vfx heap, vtable slot by slot: vfx_StandardHeap.h). The defaults do nothing.
class HeapBase {
public:
    virtual ~HeapBase() = default;                                    // +0x00, +0x08
    virtual void Free(void*) {}                                       // +0x10
    virtual void Initialize(void*, u64) {}                            // +0x18
    virtual void Finalize() {}                                        // +0x20
    virtual void* Allocate(u64 size) { return Allocate(size, 0x10); } // +0x28
    virtual void* Allocate(u64, u64) { return nullptr; }              // +0x30
    virtual u64 GetUsedSize() const { return 0; }                     // +0x38
    virtual s32 GetAllocationCount() const { return 0; }              // +0x40
    virtual u64 GetAllocatableSize() const { return 0; }              // +0x48
    virtual u64 GetSize() const { return 0; }                         // +0x50
    virtual u64 GetTotalFreeSize() const { return 0; }                // +0x58
    virtual u64 GetAllocationCounter() const { return 0; }            // +0x60
    virtual void LogAllocation() {}                                   // +0x68: empty
    virtual void Dump() const {}                                      // +0x70
};
/// A heap: frees through HeapBase; Allocator, its second base at +8, is what it is handed out as
class Heap : public HeapBase, public Allocator {
public:
    // Frees through HeapBase; allocates and counts through Allocator (both bases have these slots)
    using HeapBase::Free;
    using Allocator::Allocate;
    using Allocator::GetAllocationCount;
    using Allocator::GetSize;
    using Allocator::GetUsedSize;
    using Allocator::GetTotalFreeSize;
    using Allocator::LogAllocation;
    using Allocator::Dump;
};
static_assert(sizeof(Heap) == 0x10);

}  // namespace nn::vfx
