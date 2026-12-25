#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

/// The graphics system that the game boots before NVN, and its syncs between the GPU, the video decoders and the game
namespace nn::gs {

/// A sync is reached unless it is a fence of VideoFences' that is not: nothing else is asynchronous for the game here
struct NativeSyncHandle {
    u64 value;
    u64 reserved;   ///< 0
};
static_assert(sizeof(NativeSyncHandle) == 0x10);

/// Never blocks, not even on a fence: one that a decoder without input gave is never reached
GUEST_ANSWER_SDK(0, "every sync but a video fence is reached, and nobody would reach that one") u32 WaitNativeSync(const NativeSyncHandle& sync);
GUEST_REPLACE_SDK() bool TryWaitNativeSync(const NativeSyncHandle& sync);
GUEST_REPLACE_SDK(_ZN2nn2gs19TimedWaitNativeSyncERKNS0_16NativeSyncHandleENS_8TimeSpanE)
bool TimedWaitNativeSync(const NativeSyncHandle& sync, s64 timeout);

namespace sdk {

/// The graphics stack's working memory, which nothing uses
GUEST_ANSWER_SDK(0, "there is no graphics server: NVN is the host's", _ZN2nn2gs3sdk18BootGraphicsSystemEPvm)
u32 BootGraphicsSystem(u8* pMemory, u64 size);
GUEST_ANSWER_SDK(1, "it is there from the start") bool CheckGraphicsSystemInitialized(const char* pWho, u64 length);

}  // namespace sdk

}  // namespace nn::gs
