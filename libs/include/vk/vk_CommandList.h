// The lists that the renderer records (libs/src/vk/vk_lists.cpp): nn::gfx::CommandBuffer begins and ends them, vk_Commands.h's
// functions fill the open one, a queue runs them. A list is filled by one thread at a time, beside other lists; it is held
// and let go of from any thread
#pragma once

#include "nn/gfx/gfx_CommandList.h"
#include "nn/types.h"

namespace vk {

using nn::gfx::NativeCommandList;

/// A new list, held once by who begins it
NativeCommandList* BeginList(const nn::gfx::CommandListInfo& info);
/// The lists called, in their order. The caller holds them too
void CallLists(NativeCommandList* pList, s32 count, NativeCommandList* const* ppLists);
/// Nothing is recorded into it from now on
void EndList(NativeCommandList* pList);
void HoldList(NativeCommandList* pList);
/// One hold's end; the last one's, and the list goes
void ReleaseList(NativeCommandList* pList);

/// Since the start (a benchmark's rows)
struct ListCounts {
    s64 begun, called;
};
ListCounts GetListCounts();

/// The render jobs' lists are secondary command buffers, begun with the formats of the pass that calls them. The renderer keeps
/// them by the pass's key (its address: the pass's identity). A key it does not know has no jobs: the caller draws the pass
/// into the layer's list instead, and says so once the targets are set, which gives the key its formats
bool KnowsPassFormats(u64 passKey);
/// Whether a job can be called in the pass that the list has set: it was recorded for its formats and its size. When one was not,
/// none of the pass's jobs is called, and the caller draws the pass itself as above (hasJobs)
bool FitsPass(const NativeCommandList* pList, const NativeCommandList* pJob);
void NoteInlinePass(NativeCommandList* pList, u64 passKey, bool hasJobs);

/// The GPU's time by pass over the next presents (libs/src/vk/vk_passtime.h, ounce profile)
void MeasurePasses(s32 presents);

}  // namespace vk
