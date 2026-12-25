#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureData.h"
#include "nn/os/os_Atomic.h"
#include "nn/os/os_Thread.h"

namespace agl {

/// The graphics system, as the texture manager's last resort uses it
struct TextureRetry {
    static constexpr u32 Flag_LoadFailed = 1u << 0;
    u8 reserved00[0x210] = {};
    TexResMgr* pTexResMgr = nullptr;          // +0x210
    u8 reserved218[0x294 - 0x218] = {};
    nn::os::Atomic<u32> flags{0};                // +0x294

    /// For a texture whose request failed: asks again a few times, then takes the dummy texture
    TextureRequestResult Request(const TexRequest& req);

private:
    static constexpr s32 MaxTries = 5;
    static constexpr s32 MinFreeBlocks = 3;   // fewer: the compaction can join none into room
    TextureRequestResult RequestAgain(const TexRequest& req);
};
static_assert(NN_OFFSETOF(TextureRetry, pTexResMgr) == 0x210);
static_assert(NN_OFFSETOF(TextureRetry, flags) == 0x294);

/// What a thread asked for while it keeps account of it (the thread's value of s_RequestLogSlot; f_82ddfad0 takes it away
/// for a request that is not to be noted)
struct ThreadRequestLog {
    static constexpr s32 PathCapacity = 800;
    u8 reserved00[0x10] = {};
    u64 pathHashes[PathCapacity] = {};   // +0x10: the texture paths' hashes (MurmurHash64A, seed 0), ascending, each once
    s32 pathCount = 0;                   // +0x1910
    // (+0x1918: another list, not used here)

    /// The hash to its place, unless it is there or the list is full
    void AddPath(u64 hash);
};
static_assert(NN_OFFSETOF(ThreadRequestLog, pathHashes) == 0x10);
static_assert(NN_OFFSETOF(ThreadRequestLog, pathCount) == 0x1910);

/// The slot of the threads' logs
__attribute__((weak)) extern const nn::os::TlsSlot s_RequestLogSlot;

/// Keeps the path's hash in the thread's log, when it has one
GUEST_REPLACE(texres_note_requested_path) void NoteRequestedPath(const sead::SafeString& path);

}  // namespace agl
