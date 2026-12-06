#pragma once

#include "nn/types.h"

namespace nn::vfx {

/// The end of the last part, rounded up, and its alignment
struct AlignedSize {
    u64 size = 0;
    u64 alignment = 0;
};

/// Adds up what a block of memory must hold
class MemorySizeCounter {
public:
    void Add(u64 size, u64 alignment);   // f_814e6540
    AlignedSize Get() const { return m_Total; }

private:
    AlignedSize m_Total{};
    u64 m_PaddingSize = 0;               // of the parts' alignment
    u64 m_Count = 0;
};

/// Where CPU memory comes from
class Allocator {
public:
    virtual void* Allocate(u64 size) { return Allocate(size, 16); }
    virtual void* Allocate(u64 size, u64 alignment) { return nullptr; }   // null: no room

    template <typename T>
    T* Allocate(u64 count = 1, u64 alignment = alignof(T)) {
        return static_cast<T*>(Allocate(sizeof(T) * count, alignment));
    }
    virtual u64 GetFreeSize() const { return 0; }
    virtual s32 GetAllocationCount() const { return 0; }
    virtual u64 GetUsedSize() const { return 0; }
    virtual u64 GetSize() const { return 0; }
    virtual bool IsFreeNeeded() { return false; }                         // (?)
    virtual void Free(void*) {}

protected:
    ~Allocator() = default;
};

/// Hands out a block of memory part after part.
class LinearAllocator : public Allocator {
public:
    LinearAllocator() = default;

    using Allocator::Allocate;
    void Init(u8* pMemory, u64 size);                   // f_814e65a0
    void* Allocate(u64 size) override { return Allocate(size, 16); }
    void* Allocate(u64 size, u64 alignment) override;   // f_814e65e0; null: no room
    u64 GetFreeSize() const override { return m_Size - m_UsedSize; }
    s32 GetAllocationCount() const override { return m_AllocationCount; }
    u64 GetUsedSize() const override { return m_UsedSize; }
    u64 GetSize() const override { return m_Size; }
    bool IsFreeNeeded() override { return false; }

    u8* GetMemory() const { return m_pMemory; }

private:
    u8* m_pMemory = nullptr;
    u64 m_Size = 0;
    u64 m_UsedSize = 0;
    s32 m_AllocationCount = 0;
    u8 m_IsReady = 0;
};
static_assert(sizeof(LinearAllocator) == 0x28);

}  // namespace nn::vfx
