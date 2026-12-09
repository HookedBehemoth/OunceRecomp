#pragma once

#include <atomic>

#include "agl/agl_TexData.h"
#include "agl/agl_TexNameLock.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"
#include "sead/sead_OffsetList.h"
#include "sead/sead_TreeMap.h"

namespace agl {

/// The texture heap's blocks, one after another; the sizes count 8-byte units
struct TextureHeapBlock {
    static constexpr u32 Free = 0xd15ab1edu;
    u32 state = 0;
    s32 size = 0;
};

/// The heap the textures' texels are in. A thread moves its blocks together.
struct TextureHeap {
    u8 unk00[8] = {};
    nn::os::ReaderWriterLockType lock;         // +0x08
    u8 unk38[0x1ed0 - 0x38] = {};
    const TextureHeapBlock* pFirst = nullptr;  // +0x1ed0
    u8 unk1ed8[8] = {};
    const TextureHeapBlock* pEnd = nullptr;    // +0x1ee0

    s32 CountFreeBlocks();
};
static_assert(NN_OFFSETOF(TextureHeap, pFirst) == 0x1ed0);
static_assert(NN_OFFSETOF(TextureHeap, pEnd) == 0x1ee0);

/// A texture's part of the heap
struct TextureMemory {
    void* pAddress = nullptr;   // +0x00
    u64 heapAndFlags = 0;       // +0x08: the heap's address, and three bits of this texture's own
    u32 owner = 0;              // +0x10
    u32 size = 0;               // +0x14

    static constexpr u64 OwnFlags = 7;
    /// The same memory for another texture, which keeps its own flags and its place as the owner
    void Share(const TextureMemory& other);
};
static_assert(sizeof(TextureMemory) == 0x18);

/// Told when a texture's object is made anew
struct TextureUser {
    virtual void OnTextureChanged(TexData& texture, void* pArg) = 0;

protected:
    ~TextureUser() = default;
};

struct TextureListener {
    sead::ListNode link{};         // +0x00
    TextureUser* pUser = nullptr;  // +0x10
    void* pArg = nullptr;          // +0x18
};
static_assert(sizeof(TextureListener) == 0x20);

/// agl::TextureData: a texture by name. Textures may share one memory (an alias has its target's).
struct TextureData {
    static constexpr u8 Flag_Ready = 1 << 3;
    u16 references = 0;                          // +0x00
    std::atomic<u8> flags{0};                    // +0x02
    u8 unk03 = 0;
    std::atomic<s32> unk04{0};
    u8 unk08[0x10] = {};
    TextureMemory memory;                        // +0x18
    sead::OffsetList<TextureListener> listeners{};   // +0x30
    sead::ListNode cacheLink{};                  // +0x48: while no one has a reference
    TexData texture;                             // +0x58
    u8 unkF0[0x98] = {};
    sead::ListNode shareLink{};                  // +0x188: the textures of one memory; a chain, not a ring
    u8 unk198[0x78] = {};

    bool SharesMemory() const { return shareLink.isLinked(); }
    /// Puts this texture at the end of the other's chain, with its memory
    void ShareMemory(TextureData& other);
};
static_assert(NN_OFFSETOF(TextureData, flags) == 0x02);
static_assert(NN_OFFSETOF(TextureData, unk04) == 0x04);
static_assert(NN_OFFSETOF(TextureData, memory) == 0x18);
static_assert(NN_OFFSETOF(TextureData, listeners) == 0x30);
static_assert(NN_OFFSETOF(TextureData, cacheLink) == 0x48);
static_assert(NN_OFFSETOF(TextureData, texture) == 0x58);
static_assert(NN_OFFSETOF(TextureData, shareLink) == 0x188);
static_assert(sizeof(TextureData) == 0x210);

/// What a texture is made of without a file (texdata_from_texture_info's argument)
struct TextureInfoArg {
    const char* pName = nullptr;   // +0x00
    u32 width = 0;                 // +0x08
    u32 height = 0;                // +0x0c
    u32 unk10 = 1;
    u32 depth = 0;                 // +0x14
    u32 unk18 = 0;
    u64 unk20 = 0;
    u64 unk28 = 0;
    u32 unk30 = 0;
    u32 dimension = 0;             // +0x34
    u32 unk38[4] = {};
    const void* pTexels = nullptr; // +0x48
    const void* pTexels2 = nullptr;   // +0x50
    u8 unk58[0x68] = {};
    u32 unkC0 = 1;
    u8 unkC4[4] = {};
    const void* pUserData = nullptr;  // +0xc8
    s32 userDataCount = 0;         // +0xd0
    u8 unkD4 = 0;
    u8 unkD5[0xb] = {};
};
static_assert(NN_OFFSETOF(TextureInfoArg, depth) == 0x14);
static_assert(NN_OFFSETOF(TextureInfoArg, dimension) == 0x34);
static_assert(NN_OFFSETOF(TextureInfoArg, pTexels) == 0x48);
static_assert(NN_OFFSETOF(TextureInfoArg, unkC0) == 0xc0);
static_assert(NN_OFFSETOF(TextureInfoArg, pUserData) == 0xc8);
static_assert(NN_OFFSETOF(TextureInfoArg, unkD4) == 0xd4);
static_assert(sizeof(TextureInfoArg) == 0xe0);

/// agl::TextureDataMgr: the textures by name. Without references a texture stays, in the cache, until memory is needed.
struct TextureDataMgr {
    static constexpr s32 Result_NotFound = -2;
    static constexpr s32 Result_NoUnit = -1;

    sead::TreeMap<TexNameKey, TextureData*> textures;   // +0x00
    sead::OffsetList<TextureData> cache{};              // +0x20
    u8 unk38[8] = {};
    TextureHeap* pHeap = nullptr;                       // +0x40
    u8 unk48[0x3d0 - 0x48] = {};
    nn::os::MutexType mutex;                            // +0x3d0

    static constexpr s32 Result_Found = 2;

    TexData* Find(const char* pName);
    /// The texture of the key, without a reference
    TexData* Find(const TexNameKey& key);
    /// Takes a reference to a texture; waits until it is ready, unless the thread holds the manager. Null when there is none.
    TextureData* Take(const TexNameKey& key, TextureListener* pListener);
    /// texres_acquire: the texture of the key with a reference (Result_Found), or one made of the file's description
    /// (what making it gave: positive when it was made; Result_NoUnit without memory)
    TexData* Acquire(const TexFileData& description, const TexNameKey& key, TextureListener* pListener, s32* pResult);
    /// texres_release: gives a reference back. Without references a texture goes to the cache, and one that shares
    /// another's memory is evicted. The references left; -1 for a texture that is unknown or in the cache.
    s32 Release(const TexNameKey& key, TextureListener* pListener);
    /// A second name for a texture, which has the texture's memory. A texture that has the name already gets the
    /// memory instead of its own, and its listeners are told. The result is positive when the texture was made.
    /// A texture made of a texture info (texdata_from_texture_info_caller): the one by the key if there is one (result 2)
    TexData* AcquireFromInfo(const TextureInfoArg& info, const TexNameKey& key, TextureListener* pListener, s32* pResult);
    TexData* MakeAlias(const TexNameKey& alias, const TexNameKey& target, TextureListener* pListener, s32* pResult);

private:
    TextureData* FindData(const TexNameKey& key) const;
    void AddReference(TextureData& data, TextureListener* pListener);
};
static_assert(NN_OFFSETOF(TextureDataMgr, cache) == 0x20);
static_assert(NN_OFFSETOF(TextureDataMgr, pHeap) == 0x40);
static_assert(NN_OFFSETOF(TextureDataMgr, mutex) == 0x3d0);

/// The engine's texture data manager
__attribute__((weak)) extern TextureDataMgr* const s_pTextureDataMgr;
inline TextureDataMgr& GetTextureDataMgr() { return *s_pTextureDataMgr; }

/// The bytes a texture's user data takes beside it (nn::gfx::ResUserData's entries, 0x40 bytes each)
u64 CalcUserDataSize(const void* pUserData, s32 count);

// ---- engine calls (not ported) ----

/// Memory for a texture's object and its resource's data of a size; null when there is none
TextureData* AllocateTextureData(TextureDataMgr& mgr, u64 resourceSize);
/// Makes the texture's object from a description, with texels or without, and puts it into the manager. It may take
/// another object of the name in its place. Positive when it was made.
s32 CreateTexture(TextureDataMgr& mgr, TextureData*& pData, const TexData& description, const void* pTexels, const TexNameKey& key,
                  TextureListener* pListener);
void DestroyTexture(TextureData& data, bool unk);
void DropTextureReplace(TextureDataMgr& mgr, TextureData& data);
/// Frees the texture's memory some frames later
void FreeTextureMemoryLater(TextureDataMgr& mgr, TextureData& data);
/// Lets the heap take a memory back when it needs some, or no longer
void MarkTextureMemoryEvictable(TextureMemory& memory, bool evictable);
/// Destroys a texture without references: out of the manager, its memory freed
void EvictTexture(TextureDataMgr& mgr, TextureData& data);
/// The texture's object made of a texture info (texdata_from_texture_info): positive when it was made
s32 CreateTextureFromInfo(TextureDataMgr& mgr, TextureData*& pData, const TextureInfoArg& info, const void* pTexels, const TexNameKey& key,
                          TextureListener* pListener);
/// Starts the Replace of a texture's content with a newly loaded file's; true when it was started
bool StartTextureReplace(TextureDataMgr& mgr, void* pDevice, const TexNameKey& key, const TexFileData& description, u64 owner);

}  // namespace agl
