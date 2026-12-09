#include "agl/agl_TextureHeap.h"

#include <iterator>

namespace agl {

namespace {

constexpr u64 MinAlignment = 8;

u64 AlignUp(u64 value, u64 alignment) { return (value + alignment - 1) / alignment * alignment; }

}  // namespace

void TextureHeap::Initialize(u64 start, u64 size, s32 blockCount) {
    const std::lock_guard lock(m_Mutex);
    m_BlockCount = blockCount;
    m_Used.clear();
    m_Free.clear();
    m_FreeBySize.clear();
    m_Start = AlignUp(start, MinAlignment);
    m_Size = size - (m_Start - start);
    m_Size -= m_Size % MinAlignment;
    m_FreeSize = 0;
    m_First.address = m_Start;
    m_Last.address = m_Start + m_Size;
    if (m_Size != 0) AddFree(m_Start, m_Size);
}

void TextureHeap::AddFree(u64 address, u64 size) {
    m_Free.emplace(address, size);
    m_FreeBySize.emplace(size, address);
    m_FreeSize += size;
}

void TextureHeap::RemoveFree(std::map<u64, u64>::iterator it) {
    m_FreeBySize.erase({it->second, it->first});
    m_FreeSize -= it->second;
    m_Free.erase(it);
}

u64 TextureHeap::Allocate(u64 size, u64 alignment) {
    if (size == 0) return 0;
    if (alignment < MinAlignment) alignment = MinAlignment;
    size = AlignUp(size, MinAlignment);
    const std::lock_guard lock(m_Mutex);
    if (static_cast<s32>(m_Used.size()) >= m_BlockCount) return 0;
    // the smallest free block the aligned block fits into
    for (auto it = m_FreeBySize.lower_bound({size, 0}); it != m_FreeBySize.end(); ++it) {
        const u64 blockSize = it->first;
        const u64 blockStart = it->second;
        const u64 address = AlignUp(blockStart + HeaderSize, alignment) - HeaderSize;
        if (address + size > blockStart + blockSize) continue;
        RemoveFree(m_Free.find(blockStart));
        if (address > blockStart) AddFree(blockStart, address - blockStart);
        const u64 end = address + size;
        if (end < blockStart + blockSize) AddFree(end, blockStart + blockSize - end);
        m_Used.emplace(address, Block{size, 0, 0});
        return address;
    }
    return 0;
}

void TextureHeap::Free(u64 address) {
    const std::lock_guard lock(m_Mutex);
    const auto used = m_Used.find(address);
    if (used == m_Used.end()) return;
    u64 start = address;
    u64 size = used->second.size;
    m_Used.erase(used);
    // joined with the free blocks next to it
    auto next = m_Free.lower_bound(start);
    if (next != m_Free.begin()) {
        const auto previous = std::prev(next);
        if (previous->first + previous->second == start) {
            start = previous->first;
            size += previous->second;
            RemoveFree(previous);
        }
    }
    next = m_Free.find(start + size);
    if (next != m_Free.end()) {
        size += next->second;
        RemoveFree(next);
    }
    AddFree(start, size);
}

void TextureHeap::SetOwner(u64 address, u32 owner) {
    const std::lock_guard lock(m_Mutex);
    const auto used = m_Used.find(address);
    if (used != m_Used.end()) used->second.owner = owner;
}

void TextureHeap::SetFlag(u64 address, u8 flag, bool on) {
    const std::lock_guard lock(m_Mutex);
    const auto used = m_Used.find(address);
    if (used == m_Used.end()) return;
    used->second.flags = static_cast<u8>(on ? used->second.flags | flag : used->second.flags & ~flag);
}

bool TextureHeap::IsLocked(u64 address) const {
    const std::lock_guard lock(m_Mutex);
    const auto used = m_Used.find(address);
    return used != m_Used.end() && (used->second.flags & BlockFlag_Locked) != 0;
}

u64 TextureHeap::GetFreeSize() const {
    const std::lock_guard lock(m_Mutex);
    return m_FreeSize;
}

s32 TextureHeap::CountFreeBlocks() const {
    const std::lock_guard lock(m_Mutex);
    return m_BlockCount - static_cast<s32>(m_Used.size());
}

}  // namespace agl
