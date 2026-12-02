#pragma once

#include <atomic>

#include "agl/agl_DrawContext.h"
#include "nn/os/os_Mutex.h"
#include "nn/os/os_ReaderWriterLock.h"

namespace agl {

/// The blocks still to be loaded, one after another; the sizes count 8-byte units
struct LoadQueueBlock {
    static constexpr u32 Waiting = 0xd15ab1edu;
    u32 state = 0;
    s32 size = 0;
};

struct LoadQueue {
    u8 unk00[8] = {};
    nn::os::ReaderWriterLockType lock;        // +0x08
    u8 unk38[0x1ed0 - 0x38] = {};
    const LoadQueueBlock* pFirst = nullptr;   // +0x1ed0
    u8 unk1ed8[8] = {};
    const LoadQueueBlock* pEnd = nullptr;     // +0x1ee0

    s32 CountWaiting();
};
static_assert(NN_OFFSETOF(LoadQueue, pFirst) == 0x1ed0);
static_assert(NN_OFFSETOF(LoadQueue, pEnd) == 0x1ee0);

/// What a name's node holds, the texture inside
struct LoadedTexture {
    u8 unk00[0x58] = {};
    TexData texture;                          // +0x58
};
static_assert(NN_OFFSETOF(LoadedTexture, texture) == 0x58);

/// A tree of names, ordered by hash, then by text
struct TextureNameNode {
    TextureNameNode* pLess = nullptr;         // +0x00
    TextureNameNode* pGreater = nullptr;      // +0x08
    u8 unk10[8] = {};
    TexNameKey key;                           // +0x18
    LoadedTexture* pTexture = nullptr;        // +0x28
};
static_assert(NN_OFFSETOF(TextureNameNode, key) == 0x18);
static_assert(NN_OFFSETOF(TextureNameNode, pTexture) == 0x28);

/// The textures made while the game runs, by name
struct TextureDataMgr {
    TextureNameNode* pRoot = nullptr;         // +0x00
    u8 unk08[0x38] = {};
    LoadQueue* pLoadQueue = nullptr;          // +0x40
    u8 unk48[0x3d0 - 0x48] = {};
    nn::os::MutexType mutex;                  // +0x3d0

    TexData* Find(const char* pName);
};
static_assert(NN_OFFSETOF(TextureDataMgr, pLoadQueue) == 0x40);
static_assert(NN_OFFSETOF(TextureDataMgr, mutex) == 0x3d0);

struct TextureRequestResult {
    static constexpr u32 Status_Ready = 2;
    TexData* pTexture = nullptr;
    u32 status = 0;
};

/// The graphics system, as the texture manager's last resort uses it
struct TextureRetry {
    static constexpr u32 Flag_LoadFailed = 1u << 0;
    u8 unk00[0x210] = {};
    TexResMgr* pTexResMgr = nullptr;          // +0x210
    u8 unk218[0x294 - 0x218] = {};
    std::atomic<u32> flags{0};                // +0x294

    /// For a texture whose request failed: asks again a few times, then takes the dummy texture
    TextureRequestResult Request(const TexRequest& req);

private:
    static constexpr s32 MaxTries = 5;
    static constexpr s32 MinWaiting = 3;
    TextureRequestResult RequestAgain(const TexRequest& req);
};
static_assert(NN_OFFSETOF(TextureRetry, pTexResMgr) == 0x210);
static_assert(NN_OFFSETOF(TextureRetry, flags) == 0x294);

// ---- engine calls (not ported) ----

TextureDataMgr& GetTextureDataMgr();
TextureRequestResult RequestTextureResource(TexResMgr& mgr, const TexRequest& req, u32 flags);
/// A second name for a texture
TexData* MakeTextureAlias(TextureDataMgr& mgr, const TexNameKey& alias, const TexNameKey& target);
/// Keeps the path's hash in the thread's list, when it has one
void NoteRequestedPath(const sead::SafeString& path);

}  // namespace agl
