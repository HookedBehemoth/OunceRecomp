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

    TexData* Find(const char* pName);
    /// Takes a reference to a texture; waits until it is ready, unless the thread holds the manager. Null when there is none.
    TextureData* Take(const TexNameKey& key, TextureListener* pListener);
    /// A second name for a texture, which has the texture's memory. A texture that has the name already gets the
    /// memory instead of its own, and its listeners are told. The result is positive when the texture was made.
    TexData* MakeAlias(const TexNameKey& alias, const TexNameKey& target, TextureListener* pListener, s32* pResult);

private:
    TextureData* FindData(const TexNameKey& key) const;
    void AddReference(TextureData& data, TextureListener* pListener);
};
static_assert(NN_OFFSETOF(TextureDataMgr, cache) == 0x20);
static_assert(NN_OFFSETOF(TextureDataMgr, pHeap) == 0x40);
static_assert(NN_OFFSETOF(TextureDataMgr, mutex) == 0x3d0);

// ---- engine calls (not ported) ----

TextureDataMgr& GetTextureDataMgr();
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

}  // namespace agl
