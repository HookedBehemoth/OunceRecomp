#pragma once

#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_PassWord.h"
#include "engine/engine_Boundary.h"

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_Memory.h"
#include "sead/sead_Hash.h"
#include "sead/sead_SafeString.h"

namespace sead {
class Heap;
}

namespace agl {

struct DrawHolder;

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

/// DrawHolder::savedFlags: what is set on the holder and put back later
enum class HolderSavedFlag : u8 {
    None = 0,
    Label = 1u << 0,   // a target is pushed: cleared when it is popped
    State = 1u << 1,   // a list has a label (or a debug group is open): cleared when it ends
};
NN_UTIL_ENUM_FLAGS(HolderSavedFlag)

struct DrawState;       // agl_Draw.h
class RenderTarget;   // agl_RenderTarget.h: the job holder's target stack holds them

/// The engine's draw-job holder: the command buffer the jobs record into and the render target stack
struct JobHolder {
    u64 reserved00 = 0;
    nn::gfx::CommandBuffer commandBuffer{};        // +0x008 (its state flags +0x009, the NVN buffer +0x0d8)
    u8 reserved0E0[0x30] = {};
    void* boundState = nullptr;                    // +0x110: cleared when a target is popped
    s32 targetDepth = 0;                           // +0x118: the target stack's depth
    u8 reserved11C[4] = {};
    RenderTarget* const* ppTargets = nullptr;      // +0x120: the target stack
    u8 reserved128[0x40] = {};
    HolderSavedFlag savedFlags = HolderSavedFlag::None;   // +0x168
                                                   // into the command buffer's state flags
    u8 reserved169[0x182 - 0x169] = {};
    union {
        u8 jobKind = 0;                            // +0x182
        u8 geometryModeLocked;                     // +0x182 (VfxGfxContext)
    };
    u8 reserved183[5] = {};
};
static_assert(NN_OFFSETOF(JobHolder, commandBuffer) == 0x08);
static_assert(NN_OFFSETOF(JobHolder, boundState) == 0x110);
static_assert(NN_OFFSETOF(JobHolder, targetDepth) == 0x118);
static_assert(NN_OFFSETOF(JobHolder, ppTargets) == 0x120);
static_assert(NN_OFFSETOF(JobHolder, savedFlags) == 0x168);
static_assert(NN_OFFSETOF(JobHolder, geometryModeLocked) == 0x182);
static_assert(sizeof(JobHolder) == 0x188);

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
    u8 reserved640[0x69c - 0x640] = {};
    u8 lodCount = 0;             // +0x69c
    u8 reserved69d = 0;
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
    PassWord passWord = PassWord::None;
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
    u8 reserved61 = 0;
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
static_assert(NN_OFFSETOF(DrawContext, reserved61) == 0x61);
static_assert(NN_OFFSETOF(DrawContext, slotOverride) == 0x62);
static_assert(NN_OFFSETOF(DrawContext, viewIndex) == 0x63);
static_assert(NN_OFFSETOF(DrawContext, cascadeIndex) == 0x64);
static_assert(NN_OFFSETOF(DrawContext, stateClassMask) == 0x68);
static_assert(NN_OFFSETOF(DrawContext, pOccluder) == 0xe8);
static_assert(NN_OFFSETOF(DrawContext, pScratch) == 0x168);
static_assert(NN_OFFSETOF(DrawContext, scratchSize) == 0x170);
static_assert(sizeof(DrawContext) == 0x178);

bool SetGeometryMode(DrawContext& ctx, const ShapeResource& shape);

enum class ShaderStage : u32 {
    Vertex = 0,
    Fragment = 1,
    Geometry = 2,
    TessControl = 3,
    TessEvaluation = 4,
    Compute = 5,
    Task = 6,
    Mesh = 7,
    Stage8 = 8,
};

nn::gfx::ShaderStage ToGfxShaderStage(ShaderStage stage);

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

/// UniformBlockMember::type
enum class UniformBlockMemberType : u8 {
    Uint = 1,
    Int = 2,
    Float = 3,
    Vec3 = 7,
    Vec4 = 8,
    Raw = 0x14,   // words, an element's size and alignment given
};

// A member of a uniform / storage block's layout (12 bytes): its byte offset in a copy and its type
struct UniformBlockMember {
    u32 count = 0;          // +0x00: the member's array elements
    u32 offset = 0;         // +0x04
    u16 elementWords = 0;   // +0x08: one element's words
    u8 type = 0;            // +0x0a
    u8 reserved0b = 0;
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
static_assert(sizeof(UniformBlockLayout) == 0x10);

/// The engine's uniform block, or one of libs (its C++ table: an engine block holds the game's, GUEST_CLASS)
class GUEST_CLASS(vt_uniform_block) UniformBlock {
public:
    static constexpr s32 kCurrentCopyShift = 4;

    virtual u32 GetAlignment() const { return kUniformBlockAlignment; }
    virtual void BindStage(nn::gfx::CommandBuffer* pCmd, ShaderStage stage, s32 slot, u64 address, usize size) const;
    /// Before the CPU reads a copy the GPU wrote (slot +0x40, the storage block's does nothing)
    virtual void BeginCpuRead(u32 size) const {}
    virtual const char* GetTypeName() const { return "agl::UniformBlock"; }
    /// The kind of memory it asks for
    virtual u32 GetMemoryKind() const { return 2; }

    /// The copies lie in the range; the first is the current one. The block's NVN buffer is made over the range
    /// (made again when it had one)
    GUEST_REPLACE(ubo_object_set_buffer) void SetBuffer(const GPUMemAddress& desc, s32 copies, s32 elements);
    /// The game's bind of a range of the block to a stage's slot (the command buffer an NVN one, the stage NVN's; its
    /// table's +0x50)
    GUEST_REPLACE(uniform_block_bind) void BindStageOfGame(NvnCommandBufferObject* pNvnCommands, u32 nvnStage, s32 slot, u64 address,
                                                           u64 size) const;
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
    void SetMemoryPool(detail::MemoryPool* pPool) { m_pMemoryPool = pPool; }
    detail::MemoryPool* GetMemoryPool() const { return m_pMemoryPool; }
    u32 GetPoolSerial() const { return m_PoolSerial; }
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

    /// One copy of one element in memory of the game's ring, its NVN buffer made again (agl_UniformRing.cpp)
    void PlaceInRing(const GPUMemAddress& address, u32 size);
    /// The NVN buffer over the block's memory, the one it had finalized, and its GPU address (agl_UniformBlockAlloc.cpp)
    void MakeBuffer();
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
    /// The block's end: its NVN buffer finalized, the layout and the memory it owns given back, the CPU address, the
    /// sizes and the layout cleared (agl_UniformBlockAlloc.cpp)
    GUEST_REPLACE(ubo_object_finalize) void Finalize();

    /// The engine's block made in place, as its inlined constructor makes it: the game's table of virtual functions
    /// and its fields (the NVN buffer +0x50 left as it was), for a block of the game's that libs makes
    void ConstructOfGame();
    /// The engine's own: the layout's table for that many members, from the heap (the members are not cleared)
    GUEST_CALL(ubo_object_init) void DeclareOfGame(u32 memberCapacity, sead::Heap* pHeap);
    /// The engine's own: the layout's next member of the type, the count of elements; a raw array's (type 0x14) element
    /// size and alignment in bytes, the other types' from the type's table
    GUEST_CALL(ubo_object_add_member) void AddMemberOfGame(u8 type, u32 count, u64 rawElementSize, u64 rawAlignment);
    /// The same of a type with a size of its own
    void AddMemberOfGame(UniformBlockMemberType type, u32 count) { AddMemberOfGame(nn::util::ToUnderlying(type), count, 0, 1); }
    /// The engine's own: the copies' memory from the heap's GPU memory (its alignment, kind and name by the block's own
    /// virtual functions), every block's, libs' and the game's
    GUEST_CALL(ubo_object_pool_alloc) void AllocateMemoryOfGame(sead::Heap* pHeap, s32 copies, s32 elements);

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
    /// GetAlignment, for a block the game made too
    u32 AskAlignment() const;
    u32 AskStorageAlignment() const;   // the block is a ShaderStorageBlock
    /// An engine block's class, by the functions in its slots (the classes libs knows: AskAlignment, BindBlockStage;
    /// ShaderStorageBlock's own)
    GUEST_VIRTUAL_IS(0x28, ubo_alignment_get) bool HasUniformAlignment() const;
    GUEST_VIRTUAL_IS(0x50, uniform_block_bind) bool HasUniformBind() const;
    /// BeginCpuRead, for a block the game made too (its two kinds' do nothing: ssb_invalidate_none)
    void AskCpuRead(u32 size) const {
        if (!engine::IsEngineObject(this)) BeginCpuRead(size);
    }

    /// One element's size in memory (the alignment asked twice, as the engine's inlined code asks it)
    u32 GetAlignedSize() const {
        const u32 padded = m_Size + AskAlignment() - 1u;
        return padded & (0u - AskAlignment());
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
    /// Flushes an element of the current copy when its memory pool is CPU-cached
    GUEST_REPLACE(ubo_object_flush) void FlushElement(s32 element) const;
    /// Drops the CPU cache's lines of an element of the current copy when its memory pool is CPU-cached
    GUEST_REPLACE(ubo_object_invalidate) void InvalidateElement(s32 element) const;
    /// The same for the current copy's first element
    void FlushCurrentCopy() const { FlushElement(0); }
    void InvalidateCurrentCopy() const { InvalidateElement(0); }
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
        const u32 padded = m_Size + AskAlignment() - 1u;
        const u32 member = padded & (0u - AskAlignment());
        const u32 index = static_cast<u32>(m_ElementCount) * static_cast<u32>(m_Copies >> kCurrentCopyShift);
        return static_cast<u64>(index) * static_cast<u64>(member) + m_BaseAddress;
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
    detail::MemoryPool* m_pMemoryPool = nullptr;        // +0x30: null: no flush
    const GPUMemBlockBase* m_pMemBlock = nullptr;   // +0x38
    u32 m_Size = 0;
    u32 m_BufferSize = 0;                             // +0x44: of all the copies
    u16 m_ElementCount = 1;                           // +0x48
    u8 m_Copies = 1;                                  // +0x4a: the count, and above it the current one
    u8 m_LayoutFlags = 0;                             // +0x4b
    u8 m_Reserved4c[4] = {};
    NvnBufferObject m_Buffer = {};                    // +0x50
    u64 m_BaseAddress = 0;

    friend struct UniformBlockLayoutAssert;
};
static_assert(sizeof(UniformBlock) == 0x88);

/// The engine's (ubo_ring_16mb, not ported): a uniform block with the bytes, in the frame's ring of uniform memory
const UniformBlock* AllocFrameUniformBlock(const void* pData, u64 size);

class GUEST_CLASS(vt_shader_storage_block) ShaderStorageBlock : public UniformBlock {
public:
    // The barrier's option: flags bit 0 orders the shader's writes, bit 1 the indirect data reads
    struct BarrierOption {
        u32 unk00 = 0;
        u32 flags = 0;
    };
    static constexpr u32 BarrierFlag_Shader = 1u << 0;
    static constexpr u32 BarrierFlag_Indirect = 1u << 1;
    static u32 GetBarrierBits(const BarrierOption& option);

    u32 GetAlignment() const override { return m_Alignment; }
    void BindStage(nn::gfx::CommandBuffer* pCmd, ShaderStage stage, s32 slot, u64 address, usize size) const override;
    // After a dispatch that wrote the block: the barrier its use needs, when the GPU writes it
    virtual void Barrier(JobHolder& holder, const BarrierOption& option) const;
    // Before a dispatch or draw reads the block as indirect arguments: the indirect-data barrier
    virtual void FlushForRead(JobHolder& holder, s32 unk) const;

    /// The size bytes of the range are the block's one copy of one element; its NVN buffer is made over them
    GUEST_REPLACE(agl_ssb_set_storage) void SetStorage(const GPUMemAddress& address, u32 size);
    /// The game's bind of a range of the block to a stage's slot (its table's +0x50)
    GUEST_REPLACE(ssb_bind_stage) void BindStageOfGame(NvnCommandBufferObject* pNvnCommands, u32 nvnStage, s32 slot, u64 address,
                                                       u64 size) const;
    /// The game's barrier after a dispatch that wrote the block, when the GPU writes it (its table's +0x58), and the
    /// indirect-data barrier before a read of it (+0x10: the barrier through +0x58)
    GUEST_REPLACE(storage_block_barrier) void RecordBarrier(DrawHolder& holder, const BarrierOption& option) const;
    GUEST_REPLACE(ssb_flush_for_read) void RecordFlushForRead(DrawHolder& holder) const;
    /// The two through the block's table, as the game calls them (its own functions run inline)
    GUEST_VIRTUAL_DEFAULT(0x58, storage_block_barrier, RecordBarrier) void CallBarrier(DrawHolder& holder,
                                                                                       const BarrierOption& option) const;
    GUEST_VIRTUAL_DEFAULT(0x10, ssb_flush_for_read, RecordFlushForRead) void CallFlushForRead(DrawHolder& holder) const;

    void SetAlignment(u32 alignment) { m_Alignment = alignment; }
    u32 GetStorageAlignment() const { return m_Alignment; }
    /// The engine's block made in place, as its inlined constructor makes it: the game's table of virtual functions,
    /// one copy of one element, packed arrays, aligned to 0x40 (the NVN buffer +0x50 left as it was)
    void ConstructOfGame();
    /// An engine block's class, by its slots (UniformBlock::AskAlignment, BindBlockStage; its own barrier, and flush for
    /// a read: agl_DrawRecord.cpp)
    GUEST_VIRTUAL_IS(0x28, ssb_alignment_get) bool HasStorageAlignment() const;
    GUEST_VIRTUAL_IS(0x50, ssb_bind_stage) bool HasStorageBind() const;
    GUEST_VIRTUAL_IS(0x58, storage_block_barrier) bool HasOwnBarrier() const;
    GUEST_VIRTUAL_IS(0x10, ssb_flush_for_read) bool HasOwnFlushForRead() const;

protected:
    u32 m_Alignment = 0;    // +0x88
    u32 m_Reserved8c = 0;

    friend struct UniformBlockLayoutAssert;
};
static_assert(sizeof(ShaderStorageBlock) == 0x90);

inline u32 UniformBlock::AskAlignment() const {
    if (!engine::IsEngineObject(this)) return GetAlignment();
    if (HasUniformAlignment()) return kUniformBlockAlignment;
    if (static_cast<const ShaderStorageBlock*>(this)->HasStorageAlignment()) return AskStorageAlignment();
    engine::Fatal("a block of an unknown class");   // DEVIATION(engine-classes-known-only)
    return 0;
}

inline u32 UniformBlock::AskStorageAlignment() const { return static_cast<const ShaderStorageBlock*>(this)->GetStorageAlignment(); }

// (the virtuals defined inline: no key function, so a subclass in an RTTI-enabled unit gets its typeinfo)
inline void UniformBlock::BindStage(nn::gfx::CommandBuffer* pCmd, ShaderStage stage, s32 slot, u64 address, usize size) const {
    if (!pCmd) return;
    pCmd->SetConstantBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
}

inline void ShaderStorageBlock::BindStage(nn::gfx::CommandBuffer* pCmd, ShaderStage stage, s32 slot, u64 address,
                                   usize size) const {
    if (!pCmd) return;
    pCmd->SetUnorderedAccessBuffer(slot, ToGfxShaderStage(stage), nn::gfx::GpuAddress(address), size);
}

inline void ShaderStorageBlock::Barrier(JobHolder& holder, const BarrierOption& option) const {
    if (IsGpuWritten()) holder.commandBuffer.Barrier(GetBarrierBits(option));
}

inline u32 ShaderStorageBlock::GetBarrierBits(const BarrierOption& option) {
    const bool shader = (option.flags & BarrierFlag_Shader) != 0;
    if ((option.flags & BarrierFlag_Indirect) != 0) {
        const u32 bits = nn::gfx::BarrierBit_OrderIndirectData | nn::gfx::BarrierBit_InvalidateShader;
        return shader ? bits | nn::gfx::BarrierBit_OrderPrimitives : bits;
    }
    return shader ? nn::gfx::BarrierBit_OrderPrimitives | nn::gfx::BarrierBit_InvalidateShader : 0u;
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

}  // namespace agl
