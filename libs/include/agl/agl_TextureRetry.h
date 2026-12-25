#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_TexResMgr.h"
#include "agl/agl_TextureData.h"
#include "nn/os/os_Atomic.h"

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

// ---- engine calls (not ported) ----

/// Keeps the path's hash in the thread's list, when it has one
GUEST_CALL(texres_note_requested_path) void NoteRequestedPath(const sead::SafeString& path);

}  // namespace agl
