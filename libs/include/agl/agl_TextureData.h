#pragma once

#include "engine/engine_Boundary.h"

#include "agl/agl_TexData.h"
#include "agl/agl_TexNameLock.h"
#include "agl/agl_CompactibleHeap.h"
#include "agl/agl_TextureFormat.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_ResDic.h"
#include "sead/sead_Heap.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_Thread.h"
#include "sead/sead_TreeMap.h"

namespace agl {

struct TextureDataUnit;
struct TextureDataMgr;

/// A texture memory's own bits, the low three of its heapAndFlags (the same bits as its heap block's)
enum class TextureMemoryFlag : u64 {
    None = 0,
    Locked = 1 << 0,      // its texture is being written
    Evictable = 1 << 1,   // its texture is in the cache
    Unk2 = 1 << 2,
};
NN_UTIL_ENUM_FLAGS(TextureMemoryFlag)

/// A texture's part of the heap
struct TextureMemory {
    using Flag = TextureMemoryFlag;
    static constexpr Flag OwnFlags = Flag::Locked | Flag::Evictable | Flag::Unk2;   // the rest is the heap's address
    static constexpr u32 HeaderSize = 0x10;   // a texture's block: this header, then its texels

    void* pAddress = nullptr;   // +0x00: the block (its header, then the texels)
    u64 heapAndFlags = 0;       // +0x08: the heap's address, and three bits of this texture's own
    u32 owner = 0;              // +0x10: the texture's place in the manager, in 8 bytes
    u32 size = 0;               // +0x14: the block's bytes

    CompactibleHeap* GetHeap() const { return reinterpret_cast<CompactibleHeap*>(heapAndFlags & ~nn::util::ToUnderlying(OwnFlags)); }
    u64 GetAddress() const { return reinterpret_cast<u64>(pAddress); }
    bool Has(Flag flag) const { return (heapAndFlags & nn::util::ToUnderlying(flag)) != 0; }
    void Set(Flag flag) { heapAndFlags |= nn::util::ToUnderlying(flag); }
    void Clear(Flag flag) { heapAndFlags &= ~nn::util::ToUnderlying(flag); }
    /// The same memory for another texture, which keeps its own flags and its place as the owner
    void Share(const TextureMemory& other);
    /// Takes the other's memory, which is left empty; this (f_83537100)
    GUEST_REPLACE(texmem_take) TextureMemory& Take(TextureMemory& other);
    /// The block back to its heap (f_80696330)
    void Free();
    void SetOwner(u32 newOwner);
    /// Lets the heap take a memory back when it needs some, or no longer (texheap_mark_evictable)
    void SetEvictable(bool evictable);
    void SetUnk2(bool on);   // f_83538f40
    /// The block back to the heap (its address the memory's)
    void FreeFrom(CompactibleHeap& heap);
    /// The same as the game's function, the heap first (texmem_free)
    GUEST_REPLACE(texmem_free) static void Free(CompactibleHeap& heap, TextureMemory& memory);
};
static_assert(sizeof(TextureMemory) == 0x18);

/// Told when a texture's object is made anew: one of the game's objects (a sead delegate: its object's method called)
struct GUEST_CLASS(vt_texture_user_delegate) TextureUser {
    /// The texture made anew, with the listener's argument (texdata_rebind's call of each listener)
    GUEST_VIRTUAL(0x0) void Notify(TexData& texture, void* pArg);
};

/// Who asked for a Replace (a request's arg40), told when it is done: the texture manager's own asker (TexResOwner), or
/// one of the game's
struct GUEST_CLASS(vt_texres_owner, vt_texres_owner_base) ReplaceOwner {
    /// The key's hash, the description, whether it was copied (the manager's own: the Replace's bytes counted off)
    GUEST_VIRTUAL(0x0) void OnReplaceDone(const u32& hash, TexData& texture, bool finished);
};

struct TextureListener {
    sead::ListNode link{};         // +0x00
    TextureUser* pUser = nullptr;  // +0x10
    void* pArg = nullptr;          // +0x18
};
static_assert(sizeof(TextureListener) == 0x20);

/// The memory pool a texture's texels are in: an nn::gfx memory pool, then agl's around it (the manager's, and a
/// Replace's own)
struct TexturePoolContext {
    u8 gfxPool[0x120] = {};         // +0x000: nn::gfx::MemoryPool
    u8 aglPool[0x128] = {};         // +0x120: agl's memory pool (+0x08 its offset base, +0x10 the NVN pool)
    u8 reserved248[0x38] = {};
    u64 base = 0;                   // +0x280: the pool's first byte
    u64 end = 0;                    // +0x288

    vk::MemoryPool* GetNativePool() const { return *reinterpret_cast<vk::MemoryPool* const*>(aglPool + 0x10); }
    u64 GetOffsetBase() const { return *reinterpret_cast<const u64*>(aglPool + 0x08); }
    nn::gfx::MemoryPool* GetGfxPool() { return reinterpret_cast<nn::gfx::MemoryPool*>(gfxPool); }
    bool IsGpuOnly() const { return (aglPool[0x3a] >> 3 & 1) != 0; }
};
static_assert(NN_OFFSETOF(TexturePoolContext, aglPool) == 0x120);
static_assert(NN_OFFSETOF(TexturePoolContext, base) == 0x280);
static_assert(sizeof(TexturePoolContext) == 0x290);

struct ReplaceRequest;

/// The texture manager's unit (made in its heap "aglTextureDataMgr::Unit"): a texture by name, its description and its
/// memory in the texture heap. Textures may share one memory (an alias has its target's). Not agl::TextureData
/// (agl_DynamicTextureAllocator.h), the 0xc0 bytes a render target or a sampler holds.
struct TextureDataUnit {
    /// Its flags' bits (the flags are an atomic byte)
    enum class Flag : u8 {
        OwnMemory = 1 << 0,    // its memory is its own block (destroyed with it)
        Registered = 1 << 1,   // its object has a descriptor
        InMap = 1 << 2,
        Ready = 1 << 3,
    };
    static constexpr u64 ResourceSize = 0x1d0;     // the resource's bytes after the object, without user data
    static constexpr u32 NameCapacity = 0x7e;
    static constexpr s32 HolderNameCapacity = 4;

    bool Has(Flag flag) const { return (flags & nn::util::ToUnderlying(flag)) != 0; }
    void Set(Flag flag) { flags |= nn::util::ToUnderlying(flag); }
    void Clear(Flag flag) { flags &= static_cast<u8>(~nn::util::ToUnderlying(flag)); }

    u16 references = 0;                          // +0x00
    nn::os::Atomic<u8> flags{0};                    // +0x02: Flag
    u8 reserved03 = 0;
    nn::os::Atomic<s32> pins{0};                    // +0x04: while the texels are written: the memory is locked
    nn::os::Atomic<void*> pPinOwner{nullptr};       // +0x08: the thread changing the lock
    s32 pinDepth = 0;                            // +0x10
    u8 reserved14[4] = {};
    TextureMemory memory;                        // +0x18
    sead::OffsetList<TextureListener> listeners{};   // +0x30
    sead::ListNode cacheLink{};                  // +0x48: while no one has a reference
    TexFileData texture;                         // +0x58: its description (the dictionary pointer after it)
    u16 nameLength = 0;                          // +0xf8: the name, a ResString
    char name[NameCapacity] = {};                // +0xfa
    u8* pResource = nullptr;                     // +0x178: the resource's bytes after this object
    u64 resourceSize = 0;                        // +0x180
    sead::ListNode shareLink{};                  // +0x188: the textures of one memory; a chain, not a ring (prev: to its owner)
    ReplaceRequest* pReplace = nullptr;          // +0x198
    const char** ppHolderNames = nullptr;        // +0x1a0: holderNames: a ring of who asked for the texture last
    s32 holderNameCapacity = 0;                  // +0x1a8
    s32 holderNameStart = 0;                     // +0x1ac
    s32 holderNameCount = 0;                     // +0x1b0
    u32 reserved1b4 = 0;
    const char* holderNames[HolderNameCapacity] = {};   // +0x1b8
    TexData* pTextureArray = nullptr;            // +0x1d8: the container's one texture
    nn::util::ResDic dic{};                      // +0x1e0: the container's dictionary: the root, then the name
    nn::util::ResDic::Entry nameEntry{};         // +0x1f8
    u8 reserved208[8] = {};

    bool SharesMemory() const { return shareLink.isLinked(); }
    /// The name at the end of the ring of holders' names, the oldest dropped when it is full; false for one it has
    bool AddHolderName(const char* pHolderName);
    /// Where the ring has the name, counted from the oldest
    s32 GetHolderNamePlace(s32 index) const;
    /// The first texture of its memory's chain (which owns the memory)
    TextureDataUnit& GetMemoryOwner();
    /// Puts this texture at the end of the other's chain, with its memory
    void ShareMemory(TextureDataUnit& other);
    /// Out of its memory's chain; the next texture becomes the memory's owner (texdata_destroy's)
    void LeaveMemory();
    /// Its memory let go: freed when it is its own alone, else out of the chain (f_83537030)
    void ReleaseMemory();
    /// The texels are being written: the memory may not move (the pins of the memory's owner)
    void Pin();
    void Unpin();
    /// A block of the heap for the texture (texheap_alloc_slot): pinned while it has none; else (a Replace) a new
    /// locked block, the old memory let go
    GUEST_REPLACE(texheap_alloc_slot) bool AllocateMemory(CompactibleHeap& heap, u64 size, s32 alignment);
    /// The memory's lock as its pins say (f_807997a0)
    GUEST_REPLACE(texdata_update_lock) void UpdateLock();
    /// The texture's lock of its lock state: by the sead thread, recursive (f_8351c410, f_8351c470)
    void LockState();
    void UnlockState();
    TexContainer& GetContainer() { return *reinterpret_cast<TexContainer*>(pResource); }
};
static_assert(NN_OFFSETOF(TextureDataUnit, flags) == 0x02);
static_assert(NN_OFFSETOF(TextureDataUnit, pins) == 0x04);
static_assert(NN_OFFSETOF(TextureDataUnit, pinDepth) == 0x10);
static_assert(NN_OFFSETOF(TextureDataUnit, memory) == 0x18);
static_assert(NN_OFFSETOF(TextureDataUnit, listeners) == 0x30);
static_assert(NN_OFFSETOF(TextureDataUnit, cacheLink) == 0x48);
static_assert(NN_OFFSETOF(TextureDataUnit, texture) == 0x58);
static_assert(NN_OFFSETOF(TextureDataUnit, nameLength) == 0xf8);
static_assert(NN_OFFSETOF(TextureDataUnit, pResource) == 0x178);
static_assert(NN_OFFSETOF(TextureDataUnit, shareLink) == 0x188);
static_assert(NN_OFFSETOF(TextureDataUnit, pReplace) == 0x198);
static_assert(NN_OFFSETOF(TextureDataUnit, ppHolderNames) == 0x1a0);
static_assert(NN_OFFSETOF(TextureDataUnit, holderNames) == 0x1b8);
static_assert(NN_OFFSETOF(TextureDataUnit, pTextureArray) == 0x1d8);
static_assert(NN_OFFSETOF(TextureDataUnit, dic) == 0x1e0);
static_assert(NN_OFFSETOF(TextureDataUnit, nameEntry) == 0x1f8);
static_assert(sizeof(TextureDataUnit) == 0x210);

/// A Replace: a texture's new content, loaded beside it into a pool of its own, then put in its place (the
/// texture uses the request's pool), then copied into the heap (the texture uses its block)
struct ReplaceRequest {
    TexturePoolContext pool;                     // +0x000
    TexFileData* pDescription = nullptr;         // +0x290: &description
    TexContainer* pContainer = nullptr;          // +0x298: &container
    u64 resourceSize = 0;                        // +0x2a0
    u64 pTexels = 0;                             // +0x2a8: the pool's first byte less the block header
    u64 storageSize = 0;                         // +0x2b0
    sead::Heap* pHeap = nullptr;                 // +0x2b8
    sead::ListNode link{};                       // +0x2c0
    s8 frames = 0;                               // +0x2d0: frames to wait before the next step
    u8 reserved2d1[7] = {};
    TextureDataUnit* pData = nullptr;                // +0x2d8
    ReplaceOwner* pOwner = nullptr;              // +0x2e0: told when it is done
    TexFileData description;                     // +0x2e8
    // +0x388: the resource's bytes (the container first), then the pool's storage

    u8* GetResource() { return reinterpret_cast<u8*>(this) + sizeof(ReplaceRequest); }
};
static_assert(NN_OFFSETOF(ReplaceRequest, pDescription) == 0x290);
static_assert(NN_OFFSETOF(ReplaceRequest, link) == 0x2c0);
static_assert(NN_OFFSETOF(ReplaceRequest, pData) == 0x2d8);
static_assert(NN_OFFSETOF(ReplaceRequest, description) == 0x2e8);
static_assert(sizeof(ReplaceRequest) == 0x388);

/// A memory freed some frames later (Replace's old memory, a replaced alias's)
struct DelayedFree {
    sead::ListNode link{};       // +0x00
    TextureMemory memory;        // +0x10
    s8 frames = 0;               // +0x28
    u8 reserved29[7] = {};
};
static_assert(sizeof(DelayedFree) == 0x30);

/// What a texture is made of without a file (texdata_from_texture_info's argument)
struct TextureInfoArg {
    const char* pName = nullptr;   // +0x00
    u32 width = 0;                 // +0x08
    u32 height = 0;                // +0x0c
    u32 volumeDepth = 1;           // +0x10: to the file's arrayLength
    u32 arrayLength = 0;           // +0x14: to the file's array length
    u32 mipCount = 0;              // +0x18
    u8 reserved1c[4] = {};
    u32 alignment = 0;             // +0x20
    u8 reserved24[4] = {};
    u64 imageSize = 0;             // +0x28
    u32 format = 0;                // +0x30: the format, an agl TextureFormat
    u32 dimension = 0;             // +0x34
    u32 channelMapping[4] = {};    // +0x38: what each channel reads (above 5: 0)
    const void* pTexels = nullptr; // +0x48: mip 0, then the others' (+0x48 + 8 i)
    const void* pTexels2 = nullptr;   // +0x50
    u8 reserved58[0x68] = {};
    u32 sampleCount = 1;              // +0xc0
    u8 reservedC4[4] = {};
    const void* pUserData = nullptr;  // +0xc8
    s32 userDataCount = 0;         // +0xd0
    u8 isLinear = 0;               // +0xd4: the file's tile mode
    u8 reservedD5[0xb] = {};
};
static_assert(NN_OFFSETOF(TextureInfoArg, arrayLength) == 0x14);
static_assert(NN_OFFSETOF(TextureInfoArg, mipCount) == 0x18);
static_assert(NN_OFFSETOF(TextureInfoArg, alignment) == 0x20);
static_assert(NN_OFFSETOF(TextureInfoArg, imageSize) == 0x28);
static_assert(NN_OFFSETOF(TextureInfoArg, dimension) == 0x34);
static_assert(NN_OFFSETOF(TextureInfoArg, pTexels) == 0x48);
static_assert(NN_OFFSETOF(TextureInfoArg, sampleCount) == 0xc0);
static_assert(NN_OFFSETOF(TextureInfoArg, pUserData) == 0xc8);
static_assert(NN_OFFSETOF(TextureInfoArg, isLinear) == 0xd4);
static_assert(sizeof(TextureInfoArg) == 0xe0);

/// agl_texture_heap_create's argument
struct TextureDataMgrArg {
    sead::Heap* pHeap = nullptr;   // +0x00
    sead::Heap* pDebugHeap = nullptr;   // +0x08: for the engine's heap view (not made: DEVIATION(texture-debug-heap-view))
    s32 textureCount = 0;          // +0x10
    u8 reserved14[4] = {};
    u64 heapSize = 0;              // +0x18: the texture heap's bytes
    u64 compactionSize = 0;        // +0x20: the compaction's work area, after the heap
    s32 compactionJobs = 0;        // +0x28: the mover's jobs (texheap_compaction_job_num)
    s32 compactionPriority = 0;    // +0x2c
    u32 compactionAffinity = 0;    // +0x30
    s32 replacePriority = 0;       // +0x34
    u32 replaceAffinity = 0;       // +0x38
    s32 cacheMinimum = 0;          // +0x3c: 0: the texture count / 8
    u64 cacheThreshold = 0;        // +0x40: the free bytes the cache leaves the heap
    u8 hasReplaceThread = 0;       // +0x48
};
static_assert(NN_OFFSETOF(TextureDataMgrArg, heapSize) == 0x18);
static_assert(NN_OFFSETOF(TextureDataMgrArg, compactionAffinity) == 0x30);
static_assert(NN_OFFSETOF(TextureDataMgrArg, cacheThreshold) == 0x40);
static_assert(NN_OFFSETOF(TextureDataMgrArg, hasReplaceThread) == 0x48);

/// A sead::Delegate of the engine: an object and its member function (the threads' work)
struct ThreadCall {
    const void* pVirtuals = nullptr;   // +0x00
    void* pObject = nullptr;           // +0x08
    const void* pFunction = nullptr;   // +0x10
    u64 adjustment = 0;                // +0x18
};
static_assert(sizeof(ThreadCall) == 0x20);

/// The texture manager's flags
enum class TextureDataMgrFlag : u32 {
    None = 0,
    Initialized = 1 << 0,
    Compaction = 1 << 1,
    CheckTables = 1 << 2,   // the Compaction thread walks the heap's tables after a step
};
NN_UTIL_ENUM_FLAGS(TextureDataMgrFlag)

/// agl::TextureDataMgr: the textures by name. Without references a texture stays, in the cache, until memory is needed.
struct TextureDataMgr {
    /// What making or finding a texture gave (positive: there is one)
    enum class Result : s32 {
        NotFound = -2,   // (a Create: no memory, none to evict)
        NoUnit = -1,     // no object for it
        Made = 1,
        Found = 2,       // (another thread made it meanwhile)
    };
    using Flag = TextureDataMgrFlag;
    static constexpr s32 ReplaceFrames = 3;
    /// The messages of its threads
    enum class ThreadMessage : s32 {
        Compaction = 100,
        Replace = 200,
    };

    sead::TreeMap<TexNameKey, TextureDataUnit*> textures;   // +0x00
    sead::OffsetList<TextureDataUnit> cache{};              // +0x20: the least recently used first
    sead::Heap* pUnitHeap = nullptr;                    // +0x38: the textures' objects, Replace requests
    CompactibleHeap* pHeap = nullptr;                   // +0x40
    HeapMover* pMover = nullptr;                        // +0x48: the heap's compaction mover
    TexturePoolContext pool;                            // +0x50
    ThreadCall compactionCall{};                // +0x2e0
    sead::Thread* pCompactionThread = nullptr;          // +0x300: a sead::DelegateThread
    u32 compactionRequested = 0;                        // +0x308
    u8 reserved30c[4] = {};
    ThreadCall replaceCall{};                   // +0x310
    sead::Thread* pReplaceThread = nullptr;             // +0x330: a sead::DelegateThread, or none: the update does the work
    nn::os::Atomic<u32> replacePending{0};                 // +0x338: work for the Replace steps (hooks.c reads it)
    s32 cacheMinimum = 0;                               // +0x33c
    u64 cacheThreshold = 0;                             // +0x340: the free bytes the cache leaves the heap
    void* pPoolMemory = nullptr;                        // +0x348
    sead::OffsetList<ReplaceRequest> replaceRequests{};   // +0x350
    sead::OffsetList<ReplaceRequest> replacing{};       // +0x368: in place, the texels still in the request's pool
    sead::OffsetList<ReplaceRequest> replaceRetired{};  // +0x380: copied, the request's pool waits for its frames
    s32 copiesDone = 0;                                 // +0x398
    s32 copiesPerFrame = 5;                             // +0x39c
    sead::OffsetList<DelayedFree> delayedFrees{};       // +0x3a0
    sead::Heap* pManagerHeap = nullptr;                 // +0x3b8
    Flag mgrFlags = Flag::None;                         // +0x3c0
    u8 reserved3c4[4] = {};
    void* pDebugView = nullptr;                         // +0x3c8: (the engine's heap view; none)
    nn::os::MutexType mutex;                            // +0x3d0
    nn::os::MutexType delayedFreeMutex;                 // +0x3f0
    nn::os::MutexType updateMutex;                      // +0x410

    TextureDataMgr();
    ~TextureDataMgr();
    /// The manager ended in place, as the game's code ends it (its destructor, texdata_mgr_destruct): shut down when
    /// initialized, its mutexes and its pool's context let go
    GUEST_REPLACE(texdata_mgr_destruct) void Finalize();

    TexData* Find(const char* pName);
    /// The texture of the key, without a reference
    TexData* Find(const TexNameKey& key);
    /// Takes a reference to a texture; waits until it is ready, unless the thread holds the manager. Null when there is none.
    TextureDataUnit* Take(const TexNameKey& key, TextureListener* pListener);
    /// f_809ef1e0: Take's texture description
    GUEST_REPLACE(texdata_take_texture) TexData* TakeTexture(const TexNameKey& key, TextureListener* pListener);
    /// texres_acquire: the texture of the key with a reference (Result::Found), or one made of the file's description
    /// (what making it gave: positive when it was made; Result::NoUnit without memory)
    GUEST_REPLACE(texres_acquire) TexData* Acquire(const TexFileData& description, const TexNameKey& key, TextureListener* pListener, Result* pResult);
    /// texres_release: gives a reference back. Without references a texture goes to the cache, and one that shares
    /// another's memory is evicted. The references left; -1 for a texture that is unknown or in the cache.
    GUEST_REPLACE(texres_release) s32 Release(const TexNameKey& key, TextureListener* pListener);
    /// The references of a texture by name, 0 for none (under the mutex)
    GUEST_REPLACE(texdata_references_find) u16 FindReferences(const TexNameKey& key);
    /// A holder's name into the texture's ring of its last holders' names (the pointer kept), when the texture is known and
    /// the ring has not the name (under the mutex); whether it went in
    GUEST_REPLACE(texdata_holder_name_add) bool AddHolderName(const TexNameKey& key, const char* const& pHolderName);
    /// A texture made of a texture info (texdata_from_texture_info_caller): the one by the key if there is one (result 2)
    GUEST_REPLACE(texdata_from_texture_info_caller) TexData* AcquireFromInfo(const TextureInfoArg& info, const TexNameKey& key, TextureListener* pListener,
                                                                            Result* pResult);
    /// The same by the key of the info's name (texdata_from_texture_info_by_name)
    GUEST_REPLACE(texdata_from_texture_info_by_name) TexData* AcquireFromInfo(const TextureInfoArg& info, TextureListener* pListener, Result* pResult);
    /// A second name for a texture, which has the texture's memory. A texture that has the name already gets the
    /// memory instead of its own, and its listeners are told. The result is positive when the texture was made.
    GUEST_REPLACE(texdata_make_alias) TexData* MakeAlias(const TexNameKey& alias, const TexNameKey& target, TextureListener* pListener, Result* pResult);
    /// f_83537f20 / f_83537fc0: keeps a texture's memory locked, or lets it go; false for an unknown name
    GUEST_REPLACE(texdata_pin_by_key) bool Pin(const TexNameKey& key);
    GUEST_REPLACE(texdata_unpin_by_key) bool Unpin(const TexNameKey& key);

    /// texdata_alloc: an object for a texture whose resource has the size, evicting cached textures for room
    TextureDataUnit* AllocateData(u64 resourceSize);
    /// texdata_create: the texture's object of a description, with texels or without, in the manager. Another
    /// texture of the name may take its place (Result::Found).
    Result Create(TextureDataUnit*& pData, const TexFileData& description, const void* pTexels, const TexNameKey& key, TextureListener* pListener);
    /// texdata_from_texture_info
    Result CreateFromInfo(TextureDataUnit*& pData, const TextureInfoArg& info, const void* pTexels, const TexNameKey& key, TextureListener* pListener);
    /// texdata_evict: out of the manager, its object destroyed, its memory freed
    void Evict(TextureDataUnit& data);
    /// texdata_evict_all: the cache emptied
    GUEST_REPLACE(texdata_evict_all) void EvictAll();
    /// texdata_cache_reject_per_frame: the compaction's message, the Replace steps, the moved textures rebound, and the
    /// cache evicted while the heap is short of free bytes; true when textures were rebound
    GUEST_REPLACE(texdata_cache_reject_per_frame) bool Update();
    /// texdata_frame_update: the textures the compaction moved, rebound over their new blocks; true when there were moves
    GUEST_REPLACE(texdata_frame_update) bool ApplyMoves();
    /// texdata_replace_start: the texture's content replaced by a newly loaded file's; true when it was started
    bool StartReplace(sead::Heap* pHeap, const TexNameKey& key, const TexFileData& description, ReplaceOwner* pOwner);
    /// The Replace thread's call (texdata_replace_thread, a sead delegate's: the thread, then its message)
    GUEST_REPLACE(texdata_replace_thread) void OnReplaceMessage(sead::Thread* pThread, s64 message);
    /// The Compaction thread's call (texheap_compaction_thread, a sead delegate's: the thread, then its message): a step of
    /// the heap's compaction while one is asked for
    GUEST_REPLACE(texheap_compaction_thread) void OnCompactionMessage(sead::Thread* pThread, s64 message);
    /// agl_texture_heap_create: the heap, its pool and the Replace thread
    GUEST_REPLACE(agl_texture_heap_create) void InitializeHeap(const TextureDataMgrArg& arg);
    /// texdata_shutdown
    GUEST_REPLACE(texdata_shutdown) void Shutdown();

private:
    TextureDataUnit* FindData(const TexNameKey& key) const;
    void AddReference(TextureDataUnit& data, TextureListener* pListener);
    void Insert(TextureDataUnit& data);
    bool EvictOldest();
    TextureDataUnit* TakeOtherOf(const TexNameKey& key, TextureDataUnit*& pData, TextureListener* pListener, bool held);
    bool AllocateMemory(TextureDataUnit& data, u64 size, u32 alignment);
    void DestroyData(TextureDataUnit& data, bool unregister);
    void DropReplace(TextureDataUnit& data);
    bool DropReplaceIn(sead::OffsetList<ReplaceRequest>& list, TextureDataUnit& data);
    void FreeMemoryLater(TextureDataUnit& data);
    void FinalizeRequest(ReplaceRequest& request, bool finished);
    ReplaceRequest* MakeRequest(sead::Heap* pHeap, const TexFileData& description, TextureDataUnit& data, ReplaceOwner* pOwner);
    bool RunReplaceSteps();
    bool PutRequestsInPlace();
    bool CopyReplaced();
    bool RetireRequests();
    bool RunDelayedFrees();
    sead::Thread* MakeThread(const char* pName, ThreadCall& call, s32 priority, const u32& affinity);
};
static_assert(NN_OFFSETOF(TextureDataMgr, cache) == 0x20);
static_assert(NN_OFFSETOF(TextureDataMgr, pHeap) == 0x40);
static_assert(NN_OFFSETOF(TextureDataMgr, pool) == 0x50);
static_assert(NN_OFFSETOF(TextureDataMgr, compactionCall) == 0x2e0);
static_assert(NN_OFFSETOF(TextureDataMgr, replaceCall) == 0x310);
static_assert(NN_OFFSETOF(TextureDataMgr, replacePending) == 0x338);
static_assert(NN_OFFSETOF(TextureDataMgr, cacheThreshold) == 0x340);
static_assert(NN_OFFSETOF(TextureDataMgr, replaceRequests) == 0x350);
static_assert(NN_OFFSETOF(TextureDataMgr, copiesDone) == 0x398);
static_assert(NN_OFFSETOF(TextureDataMgr, delayedFrees) == 0x3a0);
static_assert(NN_OFFSETOF(TextureDataMgr, pManagerHeap) == 0x3b8);
static_assert(NN_OFFSETOF(TextureDataMgr, mutex) == 0x3d0);
static_assert(NN_OFFSETOF(TextureDataMgr, updateMutex) == 0x410);
static_assert(sizeof(TextureDataMgr) == 0x430);

/// The engine's texture data manager
__attribute__((weak)) extern TextureDataMgr* s_pTextureDataMgr;
inline TextureDataMgr& GetTextureDataMgr() { return *s_pTextureDataMgr; }

/// The bytes a texture's user data takes beside it (nn::gfx::ResUserData's entries, 0x40 bytes each)
u64 CalcUserDataSize(const void* pUserData, s32 count);

// ---- the instance (agl_TextureDataMgrInit.cpp) ----

/// The manager's function after its holder (f_80d322a0): made once, in the heap
GUEST_REPLACE(texdata_mgr_create_instance) TextureDataMgr* CreateTextureDataMgr(sead::Heap* pHeap);
/// f_83536ec0: the manager deleted; f_83536e30: its holder's destructor (the heap that holds it is destroyed)
GUEST_REPLACE(texdata_mgr_delete_instance) void DeleteTextureDataMgr();
GUEST_REPLACE(texdata_mgr_holder_destruct) void DestroyTextureDataMgrHolder(void* pHolder);

// ---- engine calls (not ported) ----

/// The pool context's objects made, and its pool over the memory (f_80450a30, agl's memory pool and f_80f6cf10)
void ConstructPoolContext(TexturePoolContext& pool);
void InitializePoolContext(TexturePoolContext& pool, u64 size, void* pMemory, const nn::gfx::PoolMaker& maker);
void FinalizePoolContext(TexturePoolContext& pool);
/// The compaction's mover made (f_80f6cc40), its work area given (f_80f6d4f0), and its destruction (f_80941b40)
/// The game's operator delete (of an object made in a sead heap)
GUEST_CALL(heap_operator_delete_size) void DeleteObject(void* pObject, u64 size);
/// The memory pools' page: the granularity of a pool's size and of a Replace's alignment
u64 GetPoolPageSize();
/// The pool context's objects destroyed (after FinalizePoolContext)
void DestroyPoolContext(TexturePoolContext& pool);
/// sead::IDisposer's construction for the manager's holder, and its destruction
void ConstructDisposer(void* pDisposer, sead::Heap* pHeap);
GUEST_CALL(sead_disposer_destruct) void DestroyDisposer(void* pDisposer);

// (the engine's: the manager's holder's global, the holder's table, sead's member delegate table)
__attribute__((weak)) extern void* s_pTextureDataMgrHolder;
__attribute__((weak)) extern const u8 s_TextureDataMgrHolderVirtuals[];
__attribute__((weak)) extern const u8 s_ThreadCallVirtuals[];
/// The code of the threads' calls (code pointers): the Compaction thread's (texheap_compaction_thread, which is
/// OnCompactionMessage) and the Replace thread's (texdata_replace_thread, which is OnReplaceMessage)
const void* GetCompactionThreadFunction();
const void* GetReplaceThreadFunction();

/// agl's number of an nn::gfx image format, Invalid for one it has none for
GUEST_REPLACE(agl_format_of_image_format) TextureFormat ToTextureFormat(u32 imageFormat);
/// A file's texture and its view made and registered by its name; its slot is none and the two are ended when there is
/// no id left
GUEST_REPLACE(texdata_init_nvn_texture) void InitializeFileTexture(nn::gfx::ResTexture& texture);

// ---- the host's texture events (the back end) ----

/// A texture's texels: true when the back end has them, and nothing is copied into the heap
bool OnTextureLoad(TextureDataUnit& data, const void* pTexels, bool madeByGame);
/// After the texture's objects were made (the texels a game-made texture's back end copies now)
void OnTextureInitialized(TextureDataUnit& data, const void* pTexels, bool madeByGame);
/// A texture initialized again from a description with new content (a Replace's swap; not a move, whose image stays)
void OnTextureRebind(TextureDataUnit& data, const TexData& description);
/// A texture's memory is elsewhere now: true when its image stays as it is, and only its object's place changes. (Without
/// the texture store the image is the storage's: the object is ended and made again, as the game does)
bool IsImageKeptByMove();
/// Into the cache, or out of it
void OnTextureCached(TextureDataUnit& data, bool cached);
void OnTextureDestroyed(TextureDataUnit& data);
/// The heap's free bytes the cache is evicted down to this frame (the threshold, or more when VRAM is short)
u64 GetTextureEvictionThreshold(u64 heapFree, u64 threshold);

// ---- the manager's parts the other sources use (agl_TextureData.cpp) ----
namespace detail {

class ScopedLock {
public:
    explicit ScopedLock(nn::os::MutexType& mutex) : m_Mutex(mutex) { nn::os::LockMutex(&m_Mutex); }
    ~ScopedLock() { nn::os::UnlockMutex(&m_Mutex); }
    ScopedLock(const ScopedLock&) = delete;
    ScopedLock& operator=(const ScopedLock&) = delete;

private:
    nn::os::MutexType& m_Mutex;
};

/// A description's copy over a resource: its container, mips' pointers, objects and user data there (f_83537190)
void CopyDescription(TexFileData& to, const TexFileData& from, u8* pResource);
/// The container's one texture and dictionary, the view's owner, the description in place (the slot kept)
void SetDescription(TextureDataUnit& data, TexFileData& description);
/// The mips' pointers over a block (its texels after the block's header)
void PlaceMips(TexData& texture, const u8* const* ppFrom, u16 count, u64 block);
/// The id released and the objects finalized; forget: the id and view forgotten too
GUEST_REPLACE(texdata_unregister) void Unregister(TexData& texture, bool forget);
/// texdata_rebind: the objects over a block of a pool, and the listeners told
void Rebind(TextureDataUnit& data, u64 block, const TexData& description, TexturePoolContext& pool);
/// texdata_rebind_copy: a moved texture's texels flushed where the pool maps them (the pool's mapping is the heap's
/// memory: they are in place), and its objects over its block
GUEST_REPLACE(texdata_rebind_copy) void RebindMoved(TextureDataUnit& data, TexturePoolContext& pool);
/// The memory is locked (being written)
bool IsLocked(const TextureMemory& memory);
/// crc32 of a texture's own name
u32 HashOf(const TextureDataUnit& data);

}  // namespace detail

}  // namespace agl
