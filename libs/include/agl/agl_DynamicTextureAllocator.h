#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_TextureFormat.h"
#include "guest/guest_Context.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_EnumFlags.h"
#include "sead/sead_OffsetList.h"

namespace nn::gfx {
struct ResTexture;
}

namespace vk {
struct TileImage;
}

namespace agl {

/// DynamicTextureDesc::flags: what is asked of the texture
enum class DynamicTextureDescFlag : u32 {
    None = 0,
    Linear = 1u << 0,
    Image = 1u << 1,
    Unk2 = 1u << 2,                                         // most callers set it; the allocator does not read it
    ZcullSupportStencil = 1u << 3,
    NotVirtual = 1u << 4,   // not in a virtual pool: not compressed
};
NN_UTIL_ENUM_FLAGS(DynamicTextureDescFlag)

// A dynamic texture's description (0x38 bytes)
struct DynamicTextureDesc {
    const char* pName = nullptr;                            // +0x00
    TextureFormat format = TextureFormat::Invalid;          // +0x08: an agl texture format
    u8 reserved09[3] = {};
    u32 type = 1;                   // +0x0c
    u32 width = 0;                  // +0x10
    u32 height = 0;                 // +0x14
    u32 depth = 1;                  // +0x18
    u32 mipLevels = 1;              // +0x1c
    GPUMemAddress* pExtra = nullptr;   // +0x20: gets the memory of the texture's extra part
    u32 unk28 = 0;                  // +0x28 (1, or a luma's format, from the callers; the allocator does not read it)
    u32 samples = 0;                // +0x2c
    DynamicTextureDescFlag flags = DynamicTextureDescFlag::None;  // +0x30
    u32 reserved34 = 0;             // +0x34
};
static_assert(sizeof(DynamicTextureDesc) == 0x38);
}  // namespace agl

// agl::utl::DynamicTextureAllocator: the frame's temporary textures. A pool record's arenas, one per worker, all cover the
// same memory; a texture is a block of its worker's arena

namespace agl {

/// FrameCounter::flags
enum class FrameCounterFlag : u32 {
    None = 0,
    Advances = 1u << 0,   // each frame counts (f_8066ff60)
};
NN_UTIL_ENUM_FLAGS(FrameCounterFlag)

/// The engine's count of frames
struct FrameCounter {
    const void* pVirtuals = nullptr;   // +0x00: the image's
    FrameCounterFlag flags = FrameCounterFlag::None;   // +0x08
    u32 frame = 0;           // +0x0c
    s32 eventValues = 0;     // +0x10: the GPU events' values given out (GpuEventManager::TakeValue)
};
static_assert(NN_OFFSETOF(FrameCounter, frame) == 0xc);
static_assert(NN_OFFSETOF(FrameCounter, eventValues) == 0x10);
/// The engine's (agl's)
extern FrameCounter* s_pFrameCounter;

/// What the engine knows of an agl texture format
struct TextureFormatInfo {
    u8 reserved00[8] = {};
    u8 texelBytes = 0;             // +0x08: of a block for the block compressed ones
    u8 reserved09 = 0;
    u8 isBlockCompressed = 0;      // +0x0a
    u8 reserved0b[8] = {};
    u8 blockWidth = 0;             // +0x13: in texels; 0 for the formats that are not block compressed
    u8 blockHeight = 0;            // +0x14
};
static_assert(sizeof(TextureFormatInfo) == 0x15);

/// A format's swizzle: the NVN component each channel reads
struct FormatSwizzle {
    u32 components[4];
};

/// The engine's format tables, by agl format
extern const TextureFormatInfo s_TextureFormatInfos[];
extern const FormatSwizzle s_FormatSwizzles[];

/// What a texture needs of memory
struct TextureStorage {
    u32 format = 0;          // +0x00: the key's TextureFormat
    s16 storageClass = 0;    // +0x04: which virtual pool
    u16 kind = 0;            // +0x06
    s32 alignment = 0;       // +0x08
    u64 size = 0;            // +0x10
    u64 secondSize = 0;      // +0x18: a second part (its alignment is the first's); 0: none
    u64 extraSize = 0;       // +0x20: a part the caller gets; 0: none
    s32 extraAlignment = 0;  // +0x28
    u64 totalSize = 0;       // +0x30
};
static_assert(sizeof(TextureStorage) == 0x38);
static_assert(NN_OFFSETOF(TextureStorage, secondSize) == 0x18);
static_assert(NN_OFFSETOF(TextureStorage, totalSize) == 0x30);

/// A stretch of an arena: free or a texture's
struct DynamicTextureBlock {
    sead::ListNode node{};          // +0x00
    GPUMemAddress address{};        // +0x10: the arena's own count
    u64 size = 0;                   // +0x30
    GPUMemAddress memory{};         // +0x38: the texture's
    GPUMemAddress secondMemory{};   // +0x58
    GPUMemAddress ownMemory{};      // +0x78: not the arena's; released with the block
    s16 storageClass = 0;           // +0x98
    u16 kind = 0;                   // +0x9a
    u32 format = 0;                 // +0x9c
    u8 isReusedOtherwise = 0;       // +0xa0: the memory was a texture of another class
    u8 isReusedAsOtherKind = 0;     // +0xa1
    const char* pName = nullptr;    // +0xa8
};
static_assert(NN_OFFSETOF(DynamicTextureBlock, memory) == 0x38);
static_assert(NN_OFFSETOF(DynamicTextureBlock, ownMemory) == 0x78);
static_assert(NN_OFFSETOF(DynamicTextureBlock, pName) == 0xa8);
static_assert(sizeof(DynamicTextureBlock) == 0xb0);

/// What an arena's range was last used as
struct DynamicTextureUse {
    sead::ListNode node{};
    u64 begin = 0;           // +0x10
    u64 end = 0;             // +0x18
    s16 storageClass = 0;    // +0x20
    u16 kind = 0;            // +0x22
    u32 format = 0;          // +0x24
};
static_assert(sizeof(DynamicTextureUse) == 0x28);

/// DynamicTextureArena::flags
enum class DynamicTextureArenaFlag : u8 {
    None = 0,
    LargePages = 1u << 0,   // sizes are multiples of 64 KB
};
NN_UTIL_ENUM_FLAGS(DynamicTextureArenaFlag)

struct DynamicTextureArena {
    /// A virtual pool over a record's memory, for the textures of a storage class
    struct ClassPool {
        GPUMemBlockBase* pBlock = nullptr;
        s16 storageClass = 0;
    };
    struct ClassPools {
        s32 count = 0;
        ClassPool* pItems = nullptr;
    };

    const void* pVirtuals = nullptr;                 // +0x00: the image's
    GPUMemAddress memory;                            // +0x08: without a pool: not made
    u64 end = 0;                                     // +0x28: the offset after the memory
    u64 usedSize = 0;                                // +0x30
    u64 peakSize = 0;                                // +0x38
    const ClassPools* pClassPools = nullptr;         // +0x40
    u32 blockCount = 0;                              // +0x48
    DynamicTextureBlock* pBlocks = nullptr;          // +0x50: those of the next three lists
    sead::OffsetList<DynamicTextureBlock> used;      // +0x58
    sead::OffsetList<DynamicTextureBlock> free;      // +0x70: by address
    sead::OffsetList<DynamicTextureBlock> spare;     // +0x88
    u32 useCount = 0;                                // +0xa0
    DynamicTextureUse* pUses = nullptr;              // +0xa8: those of the next two
    sead::OffsetList<DynamicTextureUse> uses;        // +0xb0: by address
    sead::OffsetList<DynamicTextureUse> spareUses;   // +0xc8
    DynamicTextureArenaFlag flags = DynamicTextureArenaFlag::None;                                    // +0xe0

    DynamicTextureArena();

    /// Over the memory, all free, for blocks of that number. The pools are the record's
    void Initialize(u32 newBlockCount, const GPUMemAddress& newMemory, u64 size, const ClassPools* pNewClassPools, sead::Heap* pHeap);
    /// The texture's block at the beginning of the first free one that is large enough
    DynamicTextureBlock* Allocate(const TextureStorage& storage, const char* pName, GPUMemAddress* pExtra);
    /// The same from the end of the last one
    DynamicTextureBlock* AllocateFromEnd(const TextureStorage& storage, const char* pName, GPUMemAddress* pExtra);
    void Free(DynamicTextureBlock& block);

    /// The memory past the last block from the beginning, and before the first one from the end
    u64 GetLastFreeOffset() const;
    u64 GetFirstFreeEnd() const;

private:
    bool Take(DynamicTextureBlock& block, const TextureStorage& storage, const char* pName, GPUMemAddress* pExtra, bool isFromEnd);
    void PlaceTexture(DynamicTextureBlock& block, const TextureStorage& storage, GPUMemAddress* pExtra, bool isFromEnd);
    void FindReuse(DynamicTextureBlock& block) const;
    void RecordUse(const DynamicTextureBlock& block);
    void RemoveFree(DynamicTextureBlock& block);
    void RemoveUse(DynamicTextureUse& use);
};
static_assert(NN_OFFSETOF(DynamicTextureArena, end) == 0x28);
static_assert(NN_OFFSETOF(DynamicTextureArena, usedSize) == 0x30);
static_assert(NN_OFFSETOF(DynamicTextureArena, pBlocks) == 0x50);
static_assert(NN_OFFSETOF(DynamicTextureArena, used) == 0x58);
static_assert(NN_OFFSETOF(DynamicTextureArena, pUses) == 0xa8);
static_assert(NN_OFFSETOF(DynamicTextureArena, uses) == 0xb0);
static_assert(NN_OFFSETOF(DynamicTextureArena, flags) == 0xe0);
static_assert(sizeof(DynamicTextureArena) == 0xe8);

struct DynamicTextureRecord {
    static constexpr u32 PersistentArena = 6;

    u8 isAdded = 0;                          // +0x00: made later, for want of memory
    u8 index = 0;                            // +0x01
    u8 reserved02[6] = {};
    GPUMemAddress memory;                    // +0x08
    u64 size = 0;                            // +0x28
    DynamicTextureArena::ClassPools classPools;   // +0x30: a virtual pool over all of it for each storage class
    u32 lastUse = 0;                         // +0x40: the frame
    u32 reserved44 = 0;
    u32 arenaCount = 0;                      // +0x48
    DynamicTextureArena* pArenas = nullptr;  // +0x50

    DynamicTextureArena& GetArena(u32 arena) { return pArenas[arena < arenaCount ? arena : 0u]; }

    /// Made in place for textures of that number: its memory, the arenas and, with virtual pools, one for each storage class. The memory
    /// is the renderer's own, outside the game's heaps, which have a place of a fixed size for it
    GUEST_REPLACE() static void Create(DynamicTextureRecord* pRecord, bool isAdded, u8 index, u32 arenaCount, u32 textureCount, u64 size, u32 attributes,
                                       sead::Heap* pHeap);
};
static_assert(sizeof(DynamicTextureArena::ClassPool) == 0x10);
static_assert(NN_OFFSETOF(DynamicTextureRecord, size) == 0x28);
static_assert(NN_OFFSETOF(DynamicTextureRecord, lastUse) == 0x40);
static_assert(NN_OFFSETOF(DynamicTextureRecord, pArenas) == 0x50);
static_assert(sizeof(DynamicTextureRecord) == 0x58);

/// DynamicTextureShape::flags: how a texture is laid out
enum class DynamicTextureShapeFlag : u8 {
    None = 0,
    Linear = 1u << 0,
    Compressible = 1u << 1,
    MinimalLayout = 1u << 2,
    VideoDecode = 1u << 3,
    Sparse = 1u << 4,
    Image = 1u << 5,
    FileTexture = 1u << 6,   // of a file's texture (TextureData::Show of one)
    ZcullSupportStencil = 1u << 7,
};
NN_UTIL_ENUM_FLAGS(DynamicTextureShapeFlag)

/// A texture's size and format, as it is registered
struct DynamicTextureShape {
    u16 width = 0;
    u16 height = 0;
    u16 depth = 0;
    u16 nvnFormat = 0;
    u8 samples = 0;       // +0x08
    u8 levels = 0;
    u16 type = 0;         // +0x0a: Type_*, NVN's texture targets
    u8 reserved0c[4] = {};
    u64 size = 0;         // +0x10: of the memory
    s32 alignment = 0;    // +0x18
    u32 secondSize = 0;   // +0x1c
    u8 swizzle[4] = {};   // +0x20
    DynamicTextureShapeFlag flags = DynamicTextureShapeFlag::None;         // +0x24
    u8 unk25 = 0;
    u16 stride = 0;       // +0x26

    static constexpr u16 Type_1d = 0;
    static constexpr u16 Type_2d = 1;
    static constexpr u16 Type_3d = 2;
    static constexpr u16 Type_1dArray = 3;
    static constexpr u16 Type_2dArray = 4;
    static constexpr u16 Type_2dMultisample = 5;
    static constexpr u16 Type_2dMultisampleArray = 6;
    static constexpr u16 Type_Cube = 8;
    static constexpr u16 Type_CubeArray = 9;
    bool IsSame(const DynamicTextureShape& other) const;
    /// A level's width, at least 1
    u32 GetLevelWidth(u32 level) const { return width >> level > 1u ? width >> level : 1u; }
    /// A level's height, at least 1 (of a one-dimensional array, its layers)
    u32 GetLevelHeight(u32 level) const {
        const u32 least = type == Type_1dArray ? height : 1u;
        return least > static_cast<u32>(height >> level) ? least : static_cast<u32>(height >> level);
    }
    /// The size a view of its first level shows: at least 1, a 1D array's height its layers as they are
    u32 GetShownWidth() const { return width > 1 ? width : 1u; }
    u32 GetShownHeight() const { return type == Type_1dArray ? height : (height > 1 ? height : 1u); }
    /// A 2D texture's levels down to 1x1: the first level at which neither side halves any more
    static u32 CountLevels(u32 width, u32 height) {
        u32 level = 1;
        for (;; level++) {
            const u32 w = width >> level, wAbove = width >> (level - 1);
            if ((w > 1 ? w : 1u) != (wAbove > 1 ? wAbove : 1u)) continue;
            const u32 h = height >> level, hAbove = height >> (level - 1);
            if ((h > 1 ? h : 1u) == (hAbove > 1 ? hAbove : 1u)) return level;
        }
    }
    /// A linear texture's row bytes: the width times its format's texel bytes (the format
    /// found by its NVN number in the agl format table, the first for none), rounded up to the device's linear texture
    /// stride alignment
    GUEST_REPLACE() u32 GetLinearStride() const;
};
static_assert(NN_OFFSETOF(DynamicTextureShape, swizzle) == 0x20);
static_assert(sizeof(DynamicTextureShape) == 0x28);

/// DynamicTextureKey::flags: what a texture is asked to be
enum class DynamicTextureKeyFlag : u32 {
    None = 0,
    Linear = 1u << 0,
    Extra = 1u << 1,
    Virtual = 1u << 2,
    MinimalLayout = 1u << 3,
    Image = 1u << 4,
    ZcullSupportStencil = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(DynamicTextureKeyFlag)

/// What textures are found again by
struct DynamicTextureKey {
    TextureFormat format = TextureFormat::Invalid;
    u8 reserved01[3] = {};
    u32 type = 0;
    u32 width = 0;
    u32 height = 0;
    u32 samples = 0;
    u16 depth = 0;
    u16 mipLevels = 0;
    DynamicTextureKeyFlag flags = DynamicTextureKeyFlag::None;
    u32 hash = 0;

    bool IsSame(const DynamicTextureKey& other) const;
};
static_assert(sizeof(DynamicTextureKey) == 0x20);

/// DynamicTextureLane::flags
enum class DynamicTextureLaneFlag : u8 {
    None = 0,
    Plan = 1u << 0,   // textures are only planned: nothing is drawn into them
};
NN_UTIL_ENUM_FLAGS(DynamicTextureLaneFlag)

struct DynamicTextureLane {
    u8 reserved000[0x280] = {};
    DynamicTextureLaneFlag flags = DynamicTextureLaneFlag::None;          // +0x280: Flag_*
    u8 arenaIndex = 0;
    u8 reserved282[6] = {};
};
static_assert(sizeof(DynamicTextureLane) == 0x288);
static_assert(NN_OFFSETOF(DynamicTextureLane, flags) == 0x280);

/// agl::TextureData: a texture's memory and shape, and its registration. A render target holds one at +0x08 (its
/// ApplyTextureData copies one in), a sampler begins with one.
struct TextureData {
    static constexpr s32 NoTexture = -1;

    GPUMemAddress memory{};              // +0x00
    GPUMemAddress secondMemory{};        // +0x20
    DynamicTextureShape shape{};         // +0x40
    s32 textureId = NoTexture;           // +0x68
    u32 reserved6c = 0;
    GPUMemAddress registeredMemory{};    // +0x70: what it was registered with
    DynamicTextureShape registeredShape{};   // +0x90
    TextureFormat format = TextureFormat::Invalid;   // +0xb8: agl's
    u8 maxLevels = 0;                    // +0xb9
    u8 state = 0;                        // +0xba
    u8 reservedbb[5] = {};

    /// Registers the texture again when its memory or shape changed, or (isForced) its format may be compressed; with a
    /// view in any case, under a new id
    GUEST_REPLACE() void Reregister(const vk::TextureView* pView, bool isForced);
    u32 GetWidth() const;
    u32 GetHeight() const;
    /// The memory as the CPU sees it: null without a block, its pool or the pool's mapping (inlined in the game)
    u8* GetCpuAddress() const;
    // For the game's own callers: nothing, the CPU and the GPU have one copy (docs/graphics/memory.md)
    GUEST_REPLACE() void InvalidateCpuCache(u64 offset, u64 size) const;
    GUEST_REPLACE() void FlushCpuCache(u64 offset, u64 size) const;
    /// The other's texture, and a reference of its registration; the one had before is given back
    void Show(const TextureData& texture);
    /// The texture over the memory; registered again when the memory or the shape changed, and (isForced) in any case when
    /// the format may be compressed
    void SetMemory(const GPUMemAddress& newMemory, bool isForced);
    static constexpr u32 Place_NotRegistered = 1u << 0;   // the memory taken as it is
    static constexpr u32 Place_NotForced = 1u << 1;
    /// The texture over the memory, as Place_* say
    GUEST_REPLACE() void Place(const GPUMemAddress& newMemory, u32 placeFlags);
    /// The texture over the other's memory, whose image it shows when their shapes are the same
    void PlaceOver(const TextureData& owner, bool isForced);
    /// A description's first texture over a terrain tile's memory
    void PlaceInTile(const GPUMemAddress& newMemory, vk::TileImage& tile);
    /// The texture over new memory, with the image it has when its shape stays
    void Move(const GPUMemAddress& newMemory);
    /// Another texture's description, registered as it is: a file's (its memory without a block)
    GUEST_REPLACE() void Show(const nn::gfx::ResTexture& texture);
    /// A reference of its registration given back
    void Unregister();
    /// A texture of the format it has, without memory (gfx_texture_info_init)
    void SetUpShape(u16 type, u32 width, u32 height, u32 depth, u32 mipLevels, DynamicTextureShapeFlag shapeFlags, u8 samples);

protected:
    void SetFormatSwizzle();
    /// A reference of its registration, made again when that was given up
    void AddReference();
    bool IsRegistered(const GPUMemAddress& withMemory) const;
    bool IsCompressible() const;

private:
    /// Reregister; pOver: the texture whose image it shows when their shapes are the same
    void RegisterOver(const vk::TextureView* pView, bool isForced, const TextureData& over);
};
static_assert(NN_OFFSETOF(TextureData, registeredMemory) == 0x70);
static_assert(NN_OFFSETOF(TextureData, format) == 0xb8);
static_assert(sizeof(TextureData) == 0xc0);

/// DynamicTexture::unk13b
enum class DynamicTextureOption : u8 {
    None = 0,
    Unregister = 1u << 0,
    NotCompressible = 1u << 5,
};
NN_UTIL_ENUM_FLAGS(DynamicTextureOption)

/// A texture the allocator gives out: an agl::TextureData with the allocator's fields
struct DynamicTexture : TextureData {
    static constexpr u8 StateFlags_All = 3;
    static constexpr u8 StateFlag_Transient = 1u << 0;

    DynamicTextureBlock* pBlock = nullptr;   // +0xc0
    TextureStorage storage{};            // +0xc8
    u8 reserved100[8] = {};
    DynamicTextureLane* pLane = nullptr; // +0x108
    u8 reserved110[0x139 - 0x110] = {};
    u8 unk139 = 0;                       // +0x139 (cleared when it is given out; no reader known)
    u8 recordIndex = 0;                  // +0x13a
    DynamicTextureOption unk13b = DynamicTextureOption::None;
    u8 unk13c = 0;                       // +0x13c (bit 0 set by Initialize; no reader known)
    u8 reserved13d = 0;
    u8 references = 0;                   // +0x13e
    u8 reserved13f = 0;
    DynamicTextureKey key{};             // +0x140
    u8 reserved160[0x20] = {};

    /// A texture of the key without memory (texdata_init_from_desc)
    void Initialize(const DynamicTextureKey& newKey);
    /// The format's own component order again
    GUEST_REPLACE() void ResetSwizzle();

private:
    void SetUpStorage();
};
static_assert(NN_OFFSETOF(DynamicTexture, pBlock) == 0xc0);
static_assert(NN_OFFSETOF(DynamicTexture, pLane) == 0x108);
static_assert(NN_OFFSETOF(DynamicTexture, recordIndex) == 0x13a);
static_assert(NN_OFFSETOF(DynamicTexture, references) == 0x13e);
static_assert(NN_OFFSETOF(DynamicTexture, key) == 0x140);
static_assert(sizeof(DynamicTexture) == 0x180);

struct DynamicTextureRequest;

/// DynamicTextureAllocator::flags
enum class DynamicTextureAllocatorFlag : u32 {
    None = 0,
    Linear = 1u << 4,
    KeepFreed = 1u << 6,
    VirtualPools = 1u << 7,
    MinimalLayout = 1u << 8,
    BarrierOnReuse = 1u << 9,
    RegisterOnReuse = 1u << 10,
    ReuseAlways = 1u << 13,
    ReuseNever = 1u << 14,
    UnregisterOnTake = 1u << 15,
    NoSearch = 1u << 17,
};
NN_UTIL_ENUM_FLAGS(DynamicTextureAllocatorFlag)

struct DynamicTextureAllocator {
    static constexpr u32 LaneCount = 7;
    static constexpr u32 BucketCount = 256;
    static constexpr u32 AllocFlag_Transient = 1u << 0;

    u64 reserved0000 = 0;
    DynamicTextureLane lanes[LaneCount];                   // +0x0008
    u32 textureCount = 0;                                  // +0x11c0
    u32 reserved11c4 = 0;
    DynamicTexture* pTextures = nullptr;                   // +0x11c8
    sead::OffsetList<DynamicTexture> buckets[BucketCount]; // +0x11d0: the kept ones by their key's hash
    sead::OffsetList<DynamicTexture> freeTextures;         // +0x29d0: the first is free the longest
    nn::os::MutexType textureMutex;                        // +0x29e8
    nn::os::MutexType memoryMutex;                         // +0x2a08
    DynamicTextureAllocatorFlag flags = DynamicTextureAllocatorFlag::None;                                         // +0x2a28
    u8 reserved2a2c[0xc] = {};
    void* pGrowHeap = nullptr;                             // +0x2a38
    u64 growSize = 0;                                      // +0x2a40: 0: no new records
    u32 recordCount = 0;                                   // +0x2a48
    u32 reserved2a4c = 0;
    DynamicTextureRecord** ppRecords = nullptr;            // +0x2a50
    u16 peakTextures = 0;                                  // +0x2a58

    /// A texture of the description; the holder may be null. A transient one is parked or gets a slot
    /// (agl_DynamicTexturePlaces.h). caller: DynamicTextureRequest::caller
    GUEST_REPLACE() DynamicTexture* Allocate(DrawHolder* pHolder, const DynamicTextureDesc& desc, u32 allocFlags, guest::ReturnAddress caller);
    /// Parks the texture, or releases it
    GUEST_REPLACE() void Free(DynamicTexture& texture);

private:
    DynamicTexture* AllocateNew(DrawHolder* pHolder, const DynamicTextureRequest& request);
    void Release(DynamicTexture& texture);
    bool IsLockedByThread();
    sead::OffsetList<DynamicTexture>& GetBucket(u32 hash) { return buckets[hash % BucketCount]; }
    DynamicTextureRecord*& GetRecord(u32 index) { return ppRecords[index < recordCount ? index : 0u]; }
    DynamicTextureKey MakeKey(const DynamicTextureDesc& desc) const;
    DynamicTexture* FindKept(const DynamicTextureKey& key);
    DynamicTexture* FindKeptOver(DynamicTexture& first, const DynamicTextureKey& key, const DynamicTextureBlock& block);
    DynamicTexture& TakeFree();
    void RemoveFromBucket(DynamicTexture& texture);
    bool Collides(u32 arenaIndex) const;
    DynamicTextureBlock* AllocateBlock(const DynamicTextureLane& lane, bool isTransient, const TextureStorage& storage,
                                       const char* pName, GPUMemAddress* pExtra, u32* pRecordIndex);
    DynamicTextureRecord* AddRecord(u32 index, u64 size);
    /// Whether the texture still needs its memory set: false when it is registered over the block already
    bool ChooseTexture(DynamicTexture*& pTexture, const DynamicTextureKey& key, const DynamicTextureBlock& block);
};
static_assert(NN_OFFSETOF(DynamicTextureAllocator, textureCount) == 0x11c0);
static_assert(NN_OFFSETOF(DynamicTextureAllocator, buckets) == 0x11d0);
static_assert(NN_OFFSETOF(DynamicTextureAllocator, freeTextures) == 0x29d0);
static_assert(NN_OFFSETOF(DynamicTextureAllocator, flags) == 0x2a28);
static_assert(NN_OFFSETOF(DynamicTextureAllocator, recordCount) == 0x2a48);
static_assert(NN_OFFSETOF(DynamicTextureAllocator, peakTextures) == 0x2a58);
/// agl's (the frame's temporary textures)
extern DynamicTextureAllocator* const s_pDynamicTextureAllocator;

}  // namespace agl
