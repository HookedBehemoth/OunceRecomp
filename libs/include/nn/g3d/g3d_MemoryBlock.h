#pragma once

#include "nn/types.h"
#include "nn/util/util_BitUtil.h"

namespace nn::g3d {

/// A part of the one piece of memory an object takes
struct MemoryBlock {
    static constexpr usize NoOffset = ~usize(0);

    usize size = 0;             // +0x00
    usize alignment = 8;        // +0x08
    usize padding = 0;          // +0x10: in front of the part, before the alignment; always 0
    usize offset = NoOffset;    // +0x18: from the memory's start, or NoOffset

    MemoryBlock() = default;
    explicit MemoryBlock(usize blockAlignment) : alignment(blockAlignment) {}

    void SetSize(usize blockSize, usize blockAlignment) {
        size = blockSize;
        alignment = blockAlignment;
        padding = 0;
        offset = NoOffset;
    }
    /// The part in the memory, null when it has no size
    template <class T>
    T* Get(void* pMemory) const {
        if (size == 0 || pMemory == nullptr) return nullptr;
        return reinterpret_cast<T*>(static_cast<u8*>(pMemory) + offset);
    }
};
static_assert(sizeof(MemoryBlock) == 0x20);
static_assert(NN_OFFSETOF(MemoryBlock, offset) == 0x18);

/// The size and alignment of the whole memory
struct MemoryLayout {
    usize size = 0;             // +0x00
    usize alignment = 0;        // +0x08: 0 before the size is calculated

    void Reset() {
        size = 0;
        alignment = 8;
    }
    /// Puts the part behind the others; a part without a size takes no place
    void Append(MemoryBlock& block) {
        if (block.size == 0) return;
        if (alignment < block.alignment) alignment = block.alignment;
        block.offset = nn::util::AlignUp(size + block.padding, block.alignment) - block.padding;
        size = block.offset + block.size;
    }
    bool Fits(usize memorySize) const { return alignment != 0 && size <= memorySize; }
};
static_assert(sizeof(MemoryLayout) == 0x10);

}  // namespace nn::g3d
