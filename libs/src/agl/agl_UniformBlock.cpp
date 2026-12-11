// A uniform or storage block's layout while its members are declared.
#include "agl/agl_DrawContext.h"
#include "engine/engine_Calls.h"
#include "sead/sead_Delegate1.h"

namespace agl {

namespace {

constexpr s32 kHeapAlignment = 8;
constexpr u32 kSizeAlignment = 0x40;
constexpr u32 kStorageBlockAlignment = 0x40;   // the engine's storage block's

u32 AlignUp(u32 value, u32 alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

}  // namespace

void UniformBlock::Declare(u32 memberCapacity, sead::Heap* pHeap) {
    auto* pLayout = new (pHeap, kHeapAlignment) UniformBlockLayout;
    m_pLayout = pLayout;
    pLayout->pMembers = new (pHeap, kHeapAlignment, std::nothrow) UniformBlockMember[memberCapacity];
    pLayout->memberCapacity = static_cast<u16>(memberCapacity);
    pLayout->memberCount = 0;
    m_Size = 0;
    m_LayoutFlags |= LayoutFlag_OwnsLayout;
}

void UniformBlock::AddMember(u32 count, u32 elementWords, u8 type, u32 alignment) {
    // (the block's own layout, made by Declare)
    auto& layout = const_cast<UniformBlockLayout&>(*m_pLayout);
    auto& member = const_cast<UniformBlockMember&>(layout.pMembers[layout.memberCount]);
    member.type = type;
    member.count = count;
    member.elementWords = static_cast<u16>(elementWords);
    member.offset = AlignUp(m_Size, alignment);
    m_Size = member.offset + member.elementWords * member.count * 4;
    layout.memberCount += 1;
    if (layout.memberCount == layout.memberCapacity) m_Size = AlignUp(m_Size, kSizeAlignment);
}

// (the element's offset before the pool is looked at, as the game asks the alignment first)
void UniformBlock::FlushElement(s32 element) const {
    const u64 offset = GetElementOffset(GetCurrentCopy(), element);
    detail::FlushCpuCache(m_pMemoryPool, offset, m_Size);
}

void UniformBlock::InvalidateElement(s32 element) const {
    const u64 offset = GetElementOffset(GetCurrentCopy(), element);
    detail::InvalidateCpuCache(m_pMemoryPool, offset, m_Size);
}

void UniformBlock::ConstructOfGame() {
    *reinterpret_cast<const void**>(this) = engine::pUniformBlockVirtuals;
    m_Unk08 = 0x10;
    m_Unk0c = 0xffff;
    m_Reserved0e[0] = 0;
    m_Reserved0e[1] = 0;
    m_pLayout = nullptr;
    m_pCpuAddress = nullptr;
    m_MemoryPoolOffset = 0;
    m_PoolSerial = 0;
    m_pMemoryPool = nullptr;
    m_pMemBlock = nullptr;
    m_Size = 0;
    m_BufferSize = 0;
    m_ElementCount = 1;
    m_Copies = 1;
    m_LayoutFlags = 0;
    m_BaseAddress = 0;
}

void ShaderStorageBlock::ConstructOfGame() {
    UniformBlock::ConstructOfGame();
    *reinterpret_cast<const void**>(this) = engine::pStorageBlockVirtuals;
    m_LayoutFlags = LayoutFlag_Std430;
    m_Alignment = kStorageBlockAlignment;
}

}  // namespace agl
