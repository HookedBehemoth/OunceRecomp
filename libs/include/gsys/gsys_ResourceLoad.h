#pragma once

#include "nn/types.h"

namespace gsys {

/// A load of the resource manager
struct ResourceLoad {
    u8 reserved00[0x30] = {};
    void* pObject = nullptr;   // +0x30: what was made of the file
};
static_assert(NN_OFFSETOF(ResourceLoad, pObject) == 0x30);

/// A resource handle's load state
struct ResourceLoadHandle {
    static constexpr u8 State_Pending = 1u << 1;
    static constexpr u8 StateMask = 0xf;
    static constexpr u32 Status_Busy = 8;

    u8 state = 0;                        // +0x00
    u8 isRequested = 0;                  // +0x01
    u8 unk02[2] = {};
    u32 status = 0;                      // +0x04
    const ResourceLoad* pLoad = nullptr; // +0x08: the pending load
};
static_assert(NN_OFFSETOF(ResourceLoadHandle, status) == 0x04);
static_assert(NN_OFFSETOF(ResourceLoadHandle, pLoad) == 0x08);

// The engine's (not ported)
bool IsResourceLoadDone(const ResourceLoadHandle& handle);     // f_836d7aa0
bool FinishResourceLoad(ResourceLoadHandle& handle);           // f_80383bc0 (no heap): makes the object of a done load
bool HasResourceLoadFailed(const ResourceLoadHandle& handle);  // f_80717dd0
bool IsResourceReady(const ResourceLoadHandle& handle);        // f_801b13c0
void ReleaseResourceLoad(ResourceLoadHandle& handle);          // f_801b4090
void CloseResourceLoad(ResourceLoadHandle& handle);            // texres_handle_release

}  // namespace gsys
