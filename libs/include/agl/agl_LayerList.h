#pragma once

#include "nn/types.h"

namespace agl {

struct JobHolder;

namespace lyr {

/// A list a worker thread recorded for a layer, or a step of one
struct LayerList {
    static constexpr u8 Flag_Recorded = 1u << 0;

    u8 reserved00[0x50] = {};
    u64 commandHandle = 0;   // +0x50: of the list's command buffer
    u8 flags = 0;            // +0x58: Flag_*
    u8 reserved59[0xf] = {};
    s32 sortKey = 0;         // +0x68
};
static_assert(NN_OFFSETOF(LayerList, commandHandle) == 0x50);
static_assert(NN_OFFSETOF(LayerList, flags) == 0x58);
static_assert(NN_OFFSETOF(LayerList, sortKey) == 0x68);

/// The recorded ones of the lists called in one command, in their order (layer_lists_call)
void CallLayerLists(JobHolder& holder, const LayerList* const* ppLists, s32 count);

}  // namespace lyr
}  // namespace agl
