#pragma once

#include <limits>

#include "agl/agl_GPUMemBlock.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_Memory.h"
#include "nvn/nvn_Enum.h"
#include "sead/sead_Hash.h"
#include "sead/sead_SafeString.h"

namespace sead {
class Heap;
}

namespace agl {

namespace GeometryMode {
constexpr u8 kMode1 = 1;
}  // namespace GeometryMode

namespace ContextFlag {
constexpr s32 kPrecompiledListsBit = 5;
constexpr u32 kGeometryMode1 = 1u << 14;
constexpr u32 kMaskSel40 = 1u << 16;
constexpr u32 kMaskSel20 = 1u << 17;
constexpr u32 kMaskSel80 = 1u << 18;
constexpr u32 kMaskSels = kMaskSel40 | kMaskSel20 | kMaskSel80;
}  // namespace ContextFlag

struct DrawState;       // agl_Draw.h
class RenderTarget;   // agl_RenderTarget.h: the job holder's target stack holds them

/// The engine's draw-job holder: the command buffer the jobs record into and the render target stack
struct JobHolder {
    u64 reserved00 = 0;
    nn::gfx::CommandBuffer commandBuffer{};        // +0x008 (its state flags +0x009, the NVN buffer +0x0d8)
    u8 reserved0E0[0x30] = {};
    u64 boundState = 0;                            // +0x110: cleared when a target is popped
    s32 targetDepth = 0;                           // +0x118: the target stack's depth
    u8 reserved11C[4] = {};
    RenderTarget* const* ppTargets = nullptr;      // +0x120: the target stack
    u8 reserved128[0x40] = {};
    u8 savedFlags = 0;                             // +0x168: bit 0 cleared when a target is popped; bit 1 restored
                                                   // into the command buffer's state flags
};
static_assert(NN_OFFSETOF(JobHolder, commandBuffer) == 0x08);
static_assert(NN_OFFSETOF(JobHolder, boundState) == 0x110);
static_assert(NN_OFFSETOF(JobHolder, targetDepth) == 0x118);
static_assert(NN_OFFSETOF(JobHolder, ppTargets) == 0x120);
static_assert(NN_OFFSETOF(JobHolder, savedFlags) == 0x168);

/// A shape's program for one pass
struct ShapePass {
    u8 reserved00[0x20] = {};
    const void* pProgram = nullptr;   // +0x20
    u8 reserved28[0x18] = {};
};
static_assert(sizeof(ShapePass) == 0x40);

struct ShapeResource {
    u8 reserved00[0x08] = {};
    const void* pFshp = nullptr;
    ShapePass passes[9] = {};                        // +0x010: by the pass byte
    u8 reserved250[0x638 - 0x250] = {};
    const void* pLodDrawLists = nullptr;
    u8 reserved640[0x69e - 0x640] = {};
    u8 geometryMode = 0;
    u8 meshKind = 0;
    u32 reserved6a0 = 0;
    u32 meshTaskCount = 0;
};
static_assert(NN_OFFSETOF(ShapeResource, pFshp) == 0x08);
static_assert(NN_OFFSETOF(ShapeResource, passes) == 0x10);
static_assert(NN_OFFSETOF(ShapeResource, pLodDrawLists) == 0x638);
static_assert(NN_OFFSETOF(ShapeResource, geometryMode) == 0x69e);
static_assert(NN_OFFSETOF(ShapeResource, meshKind) == 0x69f);
static_assert(NN_OFFSETOF(ShapeResource, meshTaskCount) == 0x6a4);
static_assert(sizeof(ShapeResource) == 0x6a8);

struct DrawContext {
    u64 passWord = 0;
    u8 reserved08[0x10] = {};
    const void* pRenderPass = nullptr;
    u8 reserved20[0x08] = {};
    JobHolder* pJob = nullptr;
    u8 reserved30[0x08] = {};
    u8 viewSlot = 0;
    u8 passByte = 0;
    u8 reserved3a = 0;
    u8 geometryMode = 0;
    u8 reserved3c[0x14] = {};
    s32 triangleCount = 0;
    s32 occluderIndexThreshold = 0;
    u8 reserved58[2] = {};
    u8 stateClass = 0xff;
    s8 stateGroup = -1;
    u32 flags = 0;
    u8 reserved60 = 0;
    u8 unk61 = 0;
    u8 slotOverride = 0xff;
    u8 viewIndex = 0xff;
    u8 cascadeIndex = 0;   // +0x64: the shadow cascade a shadow pass draws
    u8 reserved65[3] = {};
    u32 stateClassMask = 0;
    u8 reserved6c[0xe8 - 0x6c] = {};
    const void* pOccluder = nullptr;
    u8 reservedF0[0x168 - 0xf0] = {};
    u8* pScratch = nullptr;
    u32 scratchSize = 0;
    u32 reserved174 = 0;

    static constexpr u32 kNoSlot = 0xff;

    bool SetGeometryMode(const ShapeResource& shape);
    const DrawState& GetDrawState() const { return reinterpret_cast<const DrawState&>(reservedF0); }   // +0xf0
};
static_assert(NN_OFFSETOF(DrawContext, pRenderPass) == 0x18);
static_assert(NN_OFFSETOF(DrawContext, pJob) == 0x28);
static_assert(NN_OFFSETOF(DrawContext, viewSlot) == 0x38);
static_assert(NN_OFFSETOF(DrawContext, passByte) == 0x39);
static_assert(NN_OFFSETOF(DrawContext, geometryMode) == 0x3b);
static_assert(NN_OFFSETOF(DrawContext, triangleCount) == 0x50);
static_assert(NN_OFFSETOF(DrawContext, occluderIndexThreshold) == 0x54);
static_assert(NN_OFFSETOF(DrawContext, stateClass) == 0x5a);
static_assert(NN_OFFSETOF(DrawContext, stateGroup) == 0x5b);
static_assert(NN_OFFSETOF(DrawContext, flags) == 0x5c);
static_assert(NN_OFFSETOF(DrawContext, unk61) == 0x61);
static_assert(NN_OFFSETOF(DrawContext, slotOverride) == 0x62);
static_assert(NN_OFFSETOF(DrawContext, viewIndex) == 0x63);
static_assert(NN_OFFSETOF(DrawContext, cascadeIndex) == 0x64);
static_assert(NN_OFFSETOF(DrawContext, stateClassMask) == 0x68);
static_assert(NN_OFFSETOF(DrawContext, pOccluder) == 0xe8);
static_assert(NN_OFFSETOF(DrawContext, pScratch) == 0x168);
static_assert(NN_OFFSETOF(DrawContext, scratchSize) == 0x170);
static_assert(sizeof(DrawContext) == 0x178);

bool SetGeometryMode(DrawContext& ctx, const ShapeResource& shape);

nn::gfx::ShaderStage ToGfxShaderStage(nvn::ShaderStage stage);

namespace LocationWord {
constexpr u32 kNone = 0xffffffffu;
constexpr u32 kNoSlot = 0xffu;
constexpr s32 kSlot1Shift = 8;
constexpr s32 kSlot2Shift = 16;
constexpr s32 kModeShift = 24;
constexpr s32 kModeHighShift = 25;
constexpr u32 kModeHigh = 0x7fu;
}  // namespace LocationWord

enum class LocationMode : u8 {
    kGraphics = 0xff,
    kMesh = 0xfe,
    kAllStages = 0xfb,
    kCompute = 0xfd,
    kStage8 = 0xfc,
};

constexpr u32 kUniformBlockAlignment = 0x100;

// A member of a uniform / storage block's layout (12 bytes): its byte offset in a copy and its type
struct UniformBlockMember {
    u32 count = 0;          // +0x00: the member's array elements
    u32 offset = 0;         // +0x04
    u16 elementWords = 0;   // +0x08: one element's words
    u8 type = 0;            // +0x0a
    u8 unk0b = 0;
};
static_assert(NN_OFFSETOF(UniformBlockMember, offset) == 0x04);
static_assert(NN_OFFSETOF(UniformBlockMember, type) == 0x0a);
static_assert(sizeof(UniformBlockMember) == 0x0c);

// The array stride of a member type in words (type * 4 + 2: each element padded to a vec4, + 3: packed)
inline constexpr u8 kMemberStrides[0x50] = {
    0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01, 0x01, 0x01, 0x04, 0x01,
    0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x02, 0x02, 0x04, 0x02, 0x03, 0x04, 0x04, 0x04,
    0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x08, 0x08, 0x08, 0x04,
    0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c,
    0x0c, 0x0c, 0x0c, 0x0c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
};

inline u32 GetMemberTypeStride(u8 type, bool packed) {
    return kMemberStrides[static_cast<usize>(type) * 4u + (packed ? 3u : 2u)];
}

// A block's layout: its members in declaration order
struct UniformBlockLayout {
    const UniformBlockMember* pMembers = nullptr;
    u16 memberCapacity = 0;   // +0x08
    u16 memberCount = 0;      // +0x0a
};

class UniformBlock {
public:
    static constexpr s32 kCurrentCopyShift = 4;

    virtual u32 GetAlignment() const { return kUniformBlockAlignment; }
    virtual void BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const;
    /// Before the CPU reads a copy the GPU wrote (slot +0x40, the storage block's does nothing)
    virtual void BeginCpuRead(u32 size) const {}
    virtual const char* GetTypeName() const { return "agl::UniformBlock"; }
    /// The kind of memory it asks for
    virtual u32 GetMemoryKind() const { return 2; }

    /// The copies lie in the range; the first is the current one
    void SetBuffer(const GPUMemAddress& desc, s32 copies, s32 elements);
    /// Without memory yet
    void InitLayout(const UniformBlockLayout* pLayout, u32 size) {
        m_pLayout = pLayout;
        m_Size = size;
        m_LayoutFlags &= static_cast<u8>(~LayoutFlag_OwnsLayout);
    }

    bool Bind(nn::gfx::CommandBuffer* pCmd, u32 location, s32 element) const;
    bool Bind(JobHolder& job, u32 location, s32 element) const { return Bind(&job.commandBuffer, location, element); }

    void SetSize(u32 size) { m_Size = size; }
    u32 GetSize() const { return m_Size; }
    void SetElementCount(u16 count) { m_ElementCount = count; }
    u16 GetElementCount() const { return m_ElementCount; }
    void SetCopies(u8 copies) { m_Copies = copies; }
    u8 GetCopies() const { return m_Copies; }
    void SetBaseAddress(u64 address) { m_BaseAddress = address; }
    u64 GetBaseAddress() const { return m_BaseAddress; }
    /// The elements' CPU mapping, their offset in the memory pool and the pool (the cull writes an instance's
    /// elements there and flushes them when the pool is CPU-cached)
    void SetCpuAddress(void* pAddress) { m_pCpuAddress = pAddress; }
    u8* GetCpuAddress() const { return static_cast<u8*>(m_pCpuAddress); }
    void SetMemoryPoolOffset(u64 offset) { m_MemoryPoolOffset = offset; }
    u64 GetMemoryPoolOffset() const { return m_MemoryPoolOffset; }
    void SetMemoryPool(const detail::MemoryPool* pPool) { m_pMemoryPool = pPool; }
    const detail::MemoryPool* GetMemoryPool() const { return m_pMemoryPool; }
    /// A block with a memory pool is one the GPU writes (I: the barrier's test of +0x30; a barrier orders its next use)
    bool IsGpuWritten() const { return m_pMemoryPool != nullptr; }

    /// The GPU memory the copies lie in (its pool's CPU mapping is the copies' base)
    void SetMemBlock(const GPUMemBlockBase* pMemBlock) { m_pMemBlock = pMemBlock; }
    const GPUMemBlockBase* GetMemBlock() const { return m_pMemBlock; }
    /// LayoutFlag_*: how the members' arrays are laid out
    void SetLayoutFlags(u8 flags) { m_LayoutFlags = flags; }
    u8 GetLayoutFlags() const { return m_LayoutFlags; }
    static constexpr u8 LayoutFlag_OwnsLayout = 1u << 0;
    static constexpr u8 LayoutFlag_OwnsMemory = 1u << 1;
    static constexpr u8 LayoutFlag_HasBuffer = 1u << 2;
    static constexpr u8 LayoutFlag_Std430 = 1u << 3;   // the arrays' elements packed (else each padded to a vec4)

    /// Starts the block's layout (its members follow)
    void Declare(u32 memberCapacity, sead::Heap* pHeap);
    /// The layout's next member, at the next multiple of the alignment; the last one rounds the size up
    void AddMember(u32 count, u32 elementWords, u8 type, u32 alignment);
    /// Takes another block's layout and size
    void ShareLayout(const UniformBlock& block) {
        m_pLayout = block.m_pLayout;
        m_Size = block.m_Size;
        m_LayoutFlags &= static_cast<u8>(~LayoutFlag_OwnsLayout);
    }
    /// Allocates the copies, each of the elements, from the heap's GPU memory (agl_UniformBlockAlloc.cpp)
    void AllocateMemory(sead::Heap* pHeap, s32 copies, s32 elements);

    void SetLayout(const UniformBlockLayout* pLayout) { m_pLayout = pLayout; }
    const UniformBlockLayout* GetLayout() const { return m_pLayout; }
    /// The layout field itself, for a caller that replaces the pointer in place
    const UniformBlockLayout*& GetLayoutRef() { return m_pLayout; }

    /// A member's array stride in words, and the member in the current copy
    u32 GetMemberStride(s32 member) const {
        return GetMemberTypeStride(m_pLayout->pMembers[member].type, (m_LayoutFlags & LayoutFlag_Std430) != 0);
    }
    u8* GetMemberData(s32 member) const { return GetCpuAddress() + m_pLayout->pMembers[member].offset; }
    void WriteMember(s32 member, const nn::util::Float4& value) const {
        nn::util::CopyMemory(GetMemberData(member), &value, sizeof(value));
    }
    void WriteMemberVectors(s32 member, const nn::util::Float4* pValues, s32 count) const {
        u8* pData = GetMemberData(member);
        for (s32 i = 0; i < count; i++) {
            nn::util::CopyMemory(pData, &pValues[i], sizeof(nn::util::Float4));
            pData += GetMemberStride(member) * sizeof(u32);
        }
    }

    u32 GetCurrentCopy() const { return m_Copies >> kCurrentCopyShift; }
    u32 GetCopyCount() const { return m_Copies & ((1u << kCurrentCopyShift) - 1); }
    /// The copy before the current one, round the ring
    u32 GetPreviousCopy() const {
        const u32 current = GetCurrentCopy();
        const u32 count = GetCopyCount();
        if (count == 0) return current != 0 ? current - 1 : current;
        return (count + current - 1) % count;
    }
    /// One element's size in memory (the alignment asked twice, as the engine's inlined code asks it)
    u32 GetAlignedSize() const {
        const u32 padded = m_Size + GetAlignment() - 1u;
        return padded & (0u - GetAlignment());
    }
    /// The offset in the memory pool of an element of copy `copy`
    u64 GetElementOffset(u32 copy, s32 element) const {
        const s32 index = static_cast<s32>(copy * m_ElementCount + static_cast<u32>(element));
        return static_cast<u64>(static_cast<s64>(GetAlignedSize()) * index) + m_MemoryPoolOffset;
    }
    /// Its CPU address (null without a mapped memory block)
    u8* GetElementAddress(u32 copy, s32 element) const {
        const detail::MemoryPool* pPool = m_pMemBlock != nullptr ? m_pMemBlock->GetMemoryPool() : nullptr;
        u8* pBase = pPool != nullptr ? static_cast<u8*>(pPool->GetCpuAddress()) : nullptr;
        return pBase != nullptr ? pBase + GetElementOffset(copy, element) : nullptr;
    }
    /// Flushes the current copy's first element when its memory pool is CPU-cached
    void FlushCurrentCopy() const {
        auto* pPool = const_cast<detail::MemoryPool*>(m_pMemoryPool);
        if (pPool == nullptr || (pPool->GetNvnFlags() & nvn::MemoryPoolFlags_CpuCached) == 0) return;
        const u64 first = GetCurrentCacheLines();
        detail::FlushMappedRange(pPool, static_cast<s64>(first), static_cast<s64>(GetCurrentCacheLinesEnd() - first));
    }
    /// Drops the CPU cache's lines of the current copy's first element when its memory pool is CPU-cached
    void InvalidateCurrentCopy() const {
        auto* pPool = const_cast<detail::MemoryPool*>(m_pMemoryPool);
        if (pPool == nullptr || (pPool->GetNvnFlags() & nvn::MemoryPoolFlags_CpuCached) == 0) return;
        const u64 first = GetCurrentCacheLines();
        detail::InvalidateMappedRange(pPool, static_cast<s64>(first),
                                      static_cast<s64>(GetCurrentCacheLinesEnd() - first));
    }
    /// The copy after the current one, round the ring
    u32 GetNextCopy() const {
        const u32 next = GetCurrentCopy() + 1;
        const u32 count = GetCopyCount();
        return count != 0 ? next % count : next;
    }
    /// Makes a copy the current one; its CPU address is the block's
    void SetCurrentCopy(u32 copy) {
        m_Copies = static_cast<u8>((m_Copies & 0xf) | (copy << kCurrentCopyShift));
        m_pCpuAddress = GetElementAddress(copy, 0);
    }
    /// Makes the other copy the current one
    void FlipCopy() { SetCurrentCopy(~GetCurrentCopy() & 1u); }
    /// Where a member of the current copy is written
    u8* GetMemberAddress(s32 member) const { return GetCpuAddress() + m_pLayout->pMembers[member].offset; }
    // An element of the current copy: its GPU address, its CPU address
    u64 GetElementGpuAddress(u32 element) const {
        return m_BaseAddress + GetElementOffset(GetCurrentCopy(), static_cast<s32>(element)) - m_MemoryPoolOffset;
    }
    // (the mapping not checked, as the engine's: a block without one maps from its pool offset)
    u8* MapElement(u32 element) const {
        const detail::MemoryPool* pPool = m_pMemBlock != nullptr ? m_pMemBlock->GetMemoryPool() : nullptr;
        u8* pBase = pPool != nullptr ? static_cast<u8*>(pPool->GetCpuAddress()) : nullptr;
        return pBase + GetElementOffset(GetCurrentCopy(), static_cast<s32>(element));
    }

    // The GPU address of the current copy's first element (inlined where it is used: the alignment asked twice, as
    // Bind asks it)
    u64 GetCurrentGpuAddress() const {
        const u32 padded = m_Size + GetAlignment() - 1u;
        const u32 member = padded & (0u - GetAlignment());
        const u32 index = static_cast<u32>(m_ElementCount) * static_cast<u32>(m_Copies >> kCurrentCopyShift);
        return static_cast<u64>(index) * static_cast<u64>(member) + m_BaseAddress;
    }

private:
    /// The current copy's first element in the memory pool, to whole cache lines
    static constexpr u64 CacheLineMask = 0x3f;
    u64 GetCurrentCacheLines() const { return GetElementOffset(GetCurrentCopy(), 0) & ~CacheLineMask; }
    u64 GetCurrentCacheLinesEnd() const {
        return (GetElementOffset(GetCurrentCopy(), 0) + m_Size + CacheLineMask) & ~CacheLineMask;
    }

protected:
    u32 m_Unk08 = 0x10;                               // +0x08
    u16 m_Unk0c = 0xffff;                             // +0x0c
    u8 m_Reserved0e[2] = {};
    const UniformBlockLayout* m_pLayout = nullptr;   // +0x10
    void* m_pCpuAddress = nullptr;                    // +0x18
    u64 m_MemoryPoolOffset = 0;                       // +0x20
    u32 m_PoolSerial = 0;                             // +0x28
    u8 m_Reserved2c[4] = {};
    const detail::MemoryPool* m_pMemoryPool = nullptr;  // +0x30: null: no flush
    const GPUMemBlockBase* m_pMemBlock = nullptr;   // +0x38
    u32 m_Size = 0;
    u32 m_BufferSize = 0;                             // +0x44: of all the copies
    u16 m_ElementCount = 1;                           // +0x48
    u8 m_Copies = 1;                                  // +0x4a: the count, and above it the current one
    u8 m_LayoutFlags = 0;                             // +0x4b
    u8 m_Reserved4c[4] = {};
    u8 m_Buffer[0x30] = {};                           // +0x50: the NVNbuffer
    u64 m_BaseAddress = 0;

    friend struct UniformBlockLayoutAssert;
};
static_assert(sizeof(UniformBlock) == 0x88);

/// The engine's (ubo_ring_16mb, not ported): a uniform block with the bytes, in the frame's ring of uniform memory
const UniformBlock* AllocFrameUniformBlock(const void* pData, u64 size);

class ShaderStorageBlock : public UniformBlock {
public:
    // The barrier's option: flags bit 0 orders the shader's writes, bit 1 the indirect data reads
    struct BarrierOption {
        u32 unk00 = 0;
        u32 flags = 0;
    };
    static constexpr u32 BarrierFlag_Shader = 1u << 0;
    static constexpr u32 BarrierFlag_Indirect = 1u << 1;

    u32 GetAlignment() const override { return m_Alignment; }
    void BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const override;
    // After a dispatch that wrote the block: the barrier its use needs, when the GPU writes it
    virtual void Barrier(JobHolder& holder, const BarrierOption& option) const;
    // Before a dispatch or draw reads the block as indirect arguments: the indirect-data barrier
    virtual void FlushForRead(JobHolder& holder, s32 unk) const;

    void SetAlignment(u32 alignment) { m_Alignment = alignment; }
    u32 GetStorageAlignment() const { return m_Alignment; }

protected:
    u32 m_Alignment = 0;    // +0x88
    u32 m_Reserved8c = 0;

    friend struct UniformBlockLayoutAssert;
};
static_assert(sizeof(ShaderStorageBlock) == 0x90);

// (the virtuals defined inline: no key function, so a subclass in an RTTI-enabled unit gets its typeinfo)
inline void UniformBlock::BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address, usize size) const {
    if (!pCmd) return;
    pCmd->SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
}

inline void ShaderStorageBlock::BindStage(nn::gfx::CommandBuffer* pCmd, nvn::ShaderStage stage, s32 slot, u64 address,
                                   usize size) const {
    if (!pCmd) return;
    pCmd->SetUnorderedAccessBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
}

inline void ShaderStorageBlock::Barrier(JobHolder& holder, const BarrierOption& option) const {
    if (!IsGpuWritten()) return;
    const bool shader = (option.flags & BarrierFlag_Shader) != 0;
    u32 bits;
    if ((option.flags & BarrierFlag_Indirect) != 0) {
        bits = nvn::BarrierBits_OrderIndirectData | nvn::BarrierBits_InvalidateShader;
        if (shader) bits |= nvn::BarrierBits_OrderPrimitives;
    } else {
        bits = shader ? nvn::BarrierBits_OrderPrimitives | nvn::BarrierBits_InvalidateShader : 0u;
    }
    holder.commandBuffer.Barrier(bits);
}

inline void ShaderStorageBlock::FlushForRead(JobHolder& holder, s32 unk) const {
    BarrierOption option;
    option.unk00 = 0;
    option.flags = BarrierFlag_Indirect;
    Barrier(holder, option);
}

struct UniformBlockLayoutAssert {
    static_assert(NN_OFFSETOF(UniformBlock, m_pLayout) == 0x10);
    static_assert(NN_OFFSETOF(UniformBlock, m_Size) == 0x40);
    static_assert(NN_OFFSETOF(UniformBlock, m_ElementCount) == 0x48);
    static_assert(NN_OFFSETOF(UniformBlock, m_Copies) == 0x4a);
    static_assert(NN_OFFSETOF(UniformBlock, m_pCpuAddress) == 0x18);
    static_assert(NN_OFFSETOF(UniformBlock, m_MemoryPoolOffset) == 0x20);
    static_assert(NN_OFFSETOF(UniformBlock, m_pMemoryPool) == 0x30);
    static_assert(NN_OFFSETOF(UniformBlock, m_BaseAddress) == 0x80);
    static_assert(NN_OFFSETOF(UniformBlock, m_pMemBlock) == 0x38);
    static_assert(NN_OFFSETOF(UniformBlock, m_LayoutFlags) == 0x4b);
    static_assert(NN_OFFSETOF(ShaderStorageBlock, m_Alignment) == 0x88);
};

bool BindTextureLocation(nn::gfx::CommandBuffer* pCmd, u32 location, const nn::gfx::DescriptorSlot& textureSlot,
                         const nn::gfx::DescriptorSlot& samplerSlot);

struct ResString {
    u16 length;
    char text[2];
};

struct ResMaterialTex {
    u8 unk00[0x18] = {};
    const nn::gfx::TextureView** ppViews = nullptr;
    const ResString* const* ppTextureNames = nullptr;
    u8 unk28[0x70] = {};
    nn::gfx::DescriptorSlot* pSlots = nullptr;
    u8 unkA0[2] = {};
    u8 textureCount = 0;
    u8 unkA3[0x0d] = {};
};
static_assert(NN_OFFSETOF(ResMaterialTex, ppViews) == 0x18);
static_assert(NN_OFFSETOF(ResMaterialTex, ppTextureNames) == 0x20);
static_assert(NN_OFFSETOF(ResMaterialTex, pSlots) == 0x98);
static_assert(NN_OFFSETOF(ResMaterialTex, textureCount) == 0xa2);
static_assert(sizeof(ResMaterialTex) == 0xb0);

struct ResModelTex {
    u8 unk00[0x38] = {};
    ResMaterialTex* pMaterials = nullptr;
    u8 unk40[0x2c] = {};
    u16 materialCount = 0;
    u8 unk6e[0x0a] = {};
};
static_assert(NN_OFFSETOF(ResModelTex, pMaterials) == 0x38);
static_assert(NN_OFFSETOF(ResModelTex, materialCount) == 0x6c);
static_assert(sizeof(ResModelTex) == 0x78);

struct ResPatternInfo {
    u8 unk00[8] = {};
    static constexpr u16 kConstant = 0xffff;   // curveIndex: a constant
    u16 curveIndex = 0;
    u16 constantIndex = 0;
    u8 unk0c[4] = {};
};
static_assert(NN_OFFSETOF(ResPatternInfo, curveIndex) == 0x08);
static_assert(NN_OFFSETOF(ResPatternInfo, constantIndex) == 0x0a);
static_assert(sizeof(ResPatternInfo) == 0x10);

struct ResPatternConstant {
    u8 unk00[4] = {};
    s32 value = 0;
};
static_assert(NN_OFFSETOF(ResPatternConstant, value) == 0x04);
static_assert(sizeof(ResPatternConstant) == 0x08);

struct CurveCache;

/// A curve over the frames of an animation
struct ResAnimCurve {
    enum FrameType : u32 { FrameType_Float, FrameType_Fixed, FrameType_Byte };
    enum KeyType : u32 { KeyType_Word, KeyType_Half, KeyType_Byte };
    enum CurveType : u32 { CurveType_StepInt = 4, CurveType_BakedInt, CurveType_StepBool, CurveType_BakedBool };
    enum WrapMode : u32 { WrapMode_Clamp, WrapMode_Repeat, WrapMode_Mirror, WrapMode_RelativeRepeat };

    const void* pFrames = nullptr;   // +0x00: the keys' frames (FrameType)
    const void* pKeys = nullptr;     // +0x08: their values (KeyType, or a bit each)
    u16 flags = 0;                   // +0x10: see the getters
    u16 keyCount = 0;                // +0x12
    u32 reserved14 = 0;              // +0x14
    f32 startFrame = 0.0f;           // +0x18
    f32 endFrame = 0.0f;             // +0x1c
    f32 frameScale = 1.0f;           // +0x20: of scaled key frames
    union {
        s32 offset = 0;              // +0x24: added to every value
        f32 valueScale;              // +0x24: of a value-cached curve's half and byte keys
    };
    union {
        s32 delta = 0;               // +0x28: the change over the whole curve (WrapMode_RelativeRepeat)
        f32 valueOffset;             // +0x28: of a value-cached curve's half and byte keys
    };
    f32 cachedDelta = 0.0f;          // +0x2c: a value-cached curve's change over the whole curve

    FrameType GetFrameType() const { return static_cast<FrameType>(flags & 3u); }
    KeyType GetKeyType() const { return static_cast<KeyType>(flags >> 2 & 3u); }
    CurveType GetCurveType() const { return static_cast<CurveType>(flags >> 4 & 0xfu); }
    WrapMode GetPreWrap() const { return static_cast<WrapMode>(flags >> 8 & 3u); }
    WrapMode GetPostWrap() const { return static_cast<WrapMode>(flags >> 12 & 3u); }
    bool HasScaledFrames() const { return (flags >> 10 & 1u) != 0; }
    bool IsValueCached() const { return (flags >> 14 & 1u) != 0; }

    /// The curve at a frame (agl_AnimCurve.cpp)
    s32 EvalInt(CurveCache& cache, f32 frame) const;
    /// The frame within a value-cached curve, and what the turns add to its value (agl_AnimCurveCached.cpp)
    f32 WrapFrameCached(f32 frame, f32& offset) const;

private:
    /// The frame on the curve; a relative repeat moves the offset
    f32 WrapFrame(f32 frame, s32& offset) const;
    /// Of a curve whose values the cache keeps (agl_AnimCurveCached.cpp)
    s32 EvalIntCached(CurveCache& cache, f32 frame) const;
};
static_assert(sizeof(ResAnimCurve) == 0x30);

struct ResPerMaterialAnim {
    u8 unk00[0x10] = {};
    const ResPatternInfo* pPatternInfos = nullptr;
    const ResAnimCurve* pCurves = nullptr;
    const ResPatternConstant* pConstants = nullptr;
    u8 unk28[0x0c] = {};
    u16 patternCount = 0;
    u8 unk36[0x0a] = {};
};
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pPatternInfos) == 0x10);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pCurves) == 0x18);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pConstants) == 0x20);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, patternCount) == 0x34);
static_assert(sizeof(ResPerMaterialAnim) == 0x40);

struct ResMaterialAnim {
    u8 unk00[8] = {};
    const ResString* pName = nullptr;
    u8 unk10[0x18] = {};
    const ResPerMaterialAnim* pPerMaterial = nullptr;
    const nn::gfx::TextureView** ppViews = nullptr;     // +0x30
    const ResString* const* ppTextureNames = nullptr;   // +0x38
    u8 unk40[0x10] = {};
    nn::gfx::DescriptorSlot* pSlots = nullptr;          // +0x50
    u8 unk58[0xa] = {};
    u16 perMaterialCount = 0;
    u8 unk64[8] = {};
    u16 textureCount = 0;
    u8 unk6e[2] = {};

    static constexpr s32 kMaxUnique = 0x44;   // (the engine's array; it has no check)
    s32 CollectTextures(s32 (&textures)[kMaxUnique], f32 frame) const;
};
static_assert(NN_OFFSETOF(ResMaterialAnim, pName) == 0x08);
static_assert(NN_OFFSETOF(ResMaterialAnim, pPerMaterial) == 0x28);
static_assert(NN_OFFSETOF(ResMaterialAnim, ppViews) == 0x30);
static_assert(NN_OFFSETOF(ResMaterialAnim, ppTextureNames) == 0x38);
static_assert(NN_OFFSETOF(ResMaterialAnim, pSlots) == 0x50);
static_assert(NN_OFFSETOF(ResMaterialAnim, perMaterialCount) == 0x62);
static_assert(NN_OFFSETOF(ResMaterialAnim, textureCount) == 0x6c);
static_assert(sizeof(ResMaterialAnim) == 0x70);

struct ResFileTex {
    u8 unk00[0x20] = {};
    const ResString* pName = nullptr;
    ResModelTex* pModels = nullptr;
    u8 unk30[0x38] = {};
    const ResMaterialAnim* pMaterialAnims = nullptr;
    u8 unk70[0x6c] = {};
    u16 modelCount = 0;
    u8 unkDe[6] = {};
    u16 materialAnimCount = 0;
    u8 unkE6[2] = {};
};
static_assert(NN_OFFSETOF(ResFileTex, pName) == 0x20);
static_assert(NN_OFFSETOF(ResFileTex, pModels) == 0x28);
static_assert(NN_OFFSETOF(ResFileTex, pMaterialAnims) == 0x68);
static_assert(NN_OFFSETOF(ResFileTex, modelCount) == 0xdc);
static_assert(NN_OFFSETOF(ResFileTex, materialAnimCount) == 0xe4);
static_assert(sizeof(ResFileTex) == 0xe8);

struct TexData {
    u8 unk00[0x88] = {};
    const nn::gfx::TextureView* pView = nullptr;
    nn::gfx::DescriptorSlot slot{};
};
static_assert(NN_OFFSETOF(TexData, pView) == 0x88);
static_assert(NN_OFFSETOF(TexData, slot) == 0x90);
static_assert(sizeof(TexData) == 0x98);

struct TexRequest;
union TexHandle;
struct BindTexturesArg;

/// The textures that replace others, by name (UnifyTex)
struct UnifyTexTable {
    struct Node {
        Node* pNext = nullptr;
        u32 hash = 0;                  // +0x08: murmur3 of the name
        const char* pName = nullptr;   // +0x10
        const char* pTarget = nullptr; // +0x18
    };
    u32 bucketCount = 0;               // +0x00
    Node** ppBuckets = nullptr;        // +0x08: the node before a bucket's first, or null
    u8 unk10[0x20] = {};
    u32 hashCount = 0;                 // +0x30: a power of two

    /// The texture a name stands for; null for itself
    const char* Find(const char* pName) const;
};
static_assert(NN_OFFSETOF(UnifyTexTable, hashCount) == 0x30);

/// A texture as a bound view names it
struct BoundTexture {
    u8 unk00[0x60] = {};
    const ResString* pName = nullptr;
};
struct BoundTextureView {
    u8 unk00[0x40] = {};
    const BoundTexture* pTexture = nullptr;
};

struct TexNameKey {
    u32 hash = 0;
    u32 unk04 = 0;
    const char* pName = nullptr;
};

struct TexResMgr {
    u8 unk08[0x08] = {};
    char* pPath = nullptr;
    s32 pathCap = 0;
    u32 reserved1c = 0;
    u8 unk20[0x170] = {};
    const UnifyTexTable* pUnifyTable = nullptr;   // +0x190
    u8 unk198[0x58] = {};
    TexNameKey defaultTexture;                    // +0x1f0: never released
    u8 unk200[0xa9] = {};
    u8 useUnifyTable = 0;                         // +0x2a9: 1
    u8 unk2aa[6] = {};

    virtual bool IsNameResolverEnabled() const;
    virtual void ResolveName(sead::BufferedSafeString& name, const char** ppFileName, const char** ppTextureName,
                             const ResFileTex* pFile);
    virtual TexData* RequestTexture(const TexRequest& req, u32 flags);
    virtual void FindHandle(TexHandle& out, const TexNameKey& key);
    virtual void ReleaseHandle(TexHandle& handle);
    virtual void ReleaseTexture(const TexNameKey& key, u64 arg28);
    virtual u32 BindMaterialAnimTexture(const ResMaterialAnim* pAnim, s32 index, const ResFileTex* pFile, u64 arg28,
                                        u8 secondRequest, u64 arg40, u64 dummyOwner);
    /// Releases what a bind bound, and the texture that failed (agl_TextureRollback.cpp; the engine passes a copy of the
    /// argument's first 0x38 bytes)
    virtual void Rollback(const BindTexturesArg& arg, s32 bound);

    /// g3d_res_bind_textures: 1, or 0 after a texture that could not be bound (and the rollback)
    u32 BindResTextures(const BindTexturesArg& arg);

    ~TexResMgr() = default;

private:
    /// A named texture of the file into the tables' entry
    bool BindNamedTexture(const BindTexturesArg& arg, const ResString& textureName, const nn::gfx::TextureView** ppView,
                          nn::gfx::DescriptorSlot* pSlot);
    bool BindMaterialTexture(const BindTexturesArg& arg, ResMaterialTex& material, u32 index);
    bool BindMaterialTextures(const BindTexturesArg& arg, s32& bound);
    bool BindAnimTexture(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32 texture, s32& bound);
    bool BindListedAnimTextures(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32& bound);
    bool BindAnimTextures(const BindTexturesArg& arg, s32& bound);
    void ReleaseNamedTexture(const BindTexturesArg& arg, const ResString& textureName, const nn::gfx::TextureView* pView);
    void ReleaseMaterialTextures(const BindTexturesArg& arg, s32& released, s32 bound);
    void ReleaseAnimTexture(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32 texture);
    void ReleaseAnimTextures(const BindTexturesArg& arg, s32& released, s32 bound);
};
static_assert(NN_OFFSETOF(TexResMgr, pPath) == 0x10);
static_assert(NN_OFFSETOF(TexResMgr, pathCap) == 0x18);
static_assert(NN_OFFSETOF(TexResMgr, pUnifyTable) == 0x190);
static_assert(NN_OFFSETOF(TexResMgr, defaultTexture) == 0x1f0);
static_assert(NN_OFFSETOF(TexResMgr, useUnifyTable) == 0x2a9);

struct TexRequest {
    const char* pPrefix = nullptr;
    const char* pName = nullptr;
    u64 arg28 = 0;
    u8 second = 0;
    u8 unk19[7] = {};
    u64 arg40 = 0;
    u64 dummyOwner = 0;
};
static_assert(sizeof(TexRequest) == 0x30);

struct CurveCache {
    static constexpr f32 NoFrame = std::numeric_limits<f32>::infinity();
    f32 start;       // +0x00: the first frame of the key found last, or NoFrame
    f32 end;         // +0x04: the first frame behind it
    s32 key;         // +0x08
    f32 value;       // +0x0c: the key's value, when valid
    u8 unk10[0xc];
    u8 valid;        // +0x1c
    u8 unk1d[0x13];
};
static_assert(sizeof(CurveCache) == 0x30);

static_assert(NN_OFFSETOF(TexNameKey, pName) == 0x08);
static_assert(sizeof(TexNameKey) == 0x10);

union TexHandle {
    const char* pTextureName;
    u64 words[2];
    TexHandle() : words{0, 0} {}
};
static_assert(sizeof(TexHandle) == 0x10);

struct BindTexturesArg {
    const ResFileTex* pFile = nullptr;
    u8 bindMaterials = 0;
    u8 bindAnims = 0;
    u8 listedOnly = 0;
    u8 unk0b[5] = {};
    const char* const* ppAnimNames = nullptr;
    const f32* pAnimFrames = nullptr;
    s32 animCount = 0;
    u8 unk24[4] = {};
    u64 arg28 = 0;
    u64 arg30 = 0;
    u8 secondRequest = 0;
    u8 unk39[7] = {};
    u64 arg40 = 0;
    u64 dummyOwner = 0;
};
static_assert(NN_OFFSETOF(BindTexturesArg, pFile) == 0x00);
static_assert(NN_OFFSETOF(BindTexturesArg, bindMaterials) == 0x08);
static_assert(NN_OFFSETOF(BindTexturesArg, ppAnimNames) == 0x10);
static_assert(NN_OFFSETOF(BindTexturesArg, animCount) == 0x20);
static_assert(NN_OFFSETOF(BindTexturesArg, secondRequest) == 0x38);
static_assert(NN_OFFSETOF(BindTexturesArg, dummyOwner) == 0x48);
static_assert(sizeof(BindTexturesArg) == 0x50);

u32 BindResTextures(TexResMgr& mgr, const BindTexturesArg& arg);

inline u32 CalcTextureNameHash(const char* pStr) {
    return pStr ? sead::HashCRC32::calcStringHash(pStr) : 0;
}

}  // namespace agl
