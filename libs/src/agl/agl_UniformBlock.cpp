// A uniform or storage block's layout while its members are declared.
#include "agl/agl_DrawContext.h"
#include "engine/engine_Calls.h"
#include "sead/sead_Delegate1.h"
#include "nn/util/util_BitUtil.h"

namespace agl {

namespace {

constexpr s32 kHeapAlignment = 8;
constexpr u32 kSizeAlignment = 0x40;
constexpr u32 kStorageBlockAlignment = 0x40;   // the engine's storage block's

}  // namespace

void UniformBlock::Declare(s32 memberCapacity, sead::Heap* pHeap) {
    auto* pLayout = static_cast<UniformBlockLayout*>(detail::AllocHeapMemory(pHeap, sizeof(UniformBlockLayout), kHeapAlignment));
    m_pLayout = pLayout;
    const u64 size = static_cast<u64>(static_cast<s64>(memberCapacity)) * sizeof(UniformBlockMember);
    pLayout->pMembers = static_cast<UniformBlockMember*>(detail::AllocHeapMemory(pHeap, size, kHeapAlignment));
    pLayout->memberCapacity = static_cast<u16>(memberCapacity);
    pLayout->memberCount = 0;
    m_Size = 0;
    m_LayoutFlags |= LayoutFlag_OwnsLayout;
}

void UniformBlock::AddMember(UniformBlockMemberType type, u32 count, u64 rawElementSize, u64 rawAlignment) {
    const u8 number = nn::util::ToUnderlying(type);
    u32 elementWords = 0;
    u32 alignmentWords = 0;
    if (type == UniformBlockMemberType::Raw) {
        elementWords = static_cast<u32>(rawElementSize / sizeof(u32));
        alignmentWords = static_cast<u32>(rawAlignment / sizeof(u32));
    } else if (count == 1) {
        elementWords = kMemberStrides[number * 4u];
        alignmentWords = kMemberStrides[number * 4u + 1u];
    } else {   // (an array: each element at its stride)
        elementWords = alignmentWords = GetMemberTypeStride(number, (m_LayoutFlags & LayoutFlag_Std430) != 0);
    }
    AddMember(count, elementWords, number, alignmentWords * sizeof(u32));
}

void UniformBlock::AddMember(u32 count, u32 elementWords, u8 type, u32 alignment) {
    // (the block's own layout, made by Declare)
    auto& layout = const_cast<UniformBlockLayout&>(*m_pLayout);
    auto& member = const_cast<UniformBlockMember&>(layout.pMembers[layout.memberCount]);
    member.type = type;
    member.count = count;
    member.elementWords = static_cast<u16>(elementWords);
    member.offset = nn::util::AlignUp<u32>(m_Size, alignment);
    m_Size = member.offset + member.elementWords * member.count * 4;
    layout.memberCount += 1;
    if (layout.memberCount == layout.memberCapacity) m_Size = nn::util::AlignUp<u32>(m_Size, kSizeAlignment);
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
