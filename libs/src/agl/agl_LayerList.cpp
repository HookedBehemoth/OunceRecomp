#include "agl/agl_LayerList.h"

#include <cstdio>
#include <cstdlib>

#include "agl/agl_DrawContext.h"
#include "nvn/nvn_Procs.h"

namespace agl::lyr {

namespace {

constexpr s32 kMaxLists = 0x40;

/// The word the engine sets in the NVN command buffer before it calls lists (meaning unknown; inlined NVN code)
void MarkCallsLists(void* pCmd) { static_cast<u8*>(pCmd)[0x10] = 1; }

}  // namespace

void CallLayerLists(JobHolder& holder, const LayerList* const* ppLists, s32 count) {
    u64 handles[kMaxLists];
    s32 handleCount = 0;
    for (s32 i = 0; i < count; ++i) {
        if ((ppLists[i]->flags & LayerList::Flag_Recorded) == 0) continue;
        if (handleCount == kMaxLists) {
            std::fputs("agl::lyr::CallLayerLists: more lists than the engine's array holds\n", stderr);
            std::abort();
        }
        handles[handleCount++] = ppLists[i]->commandHandle;
    }
    if (handleCount <= 0) return;
    void* pCmd = holder.commandBuffer.GetNativeCommandBuffer();
    MarkCallsLists(pCmd);
    // (the engine's other branch writes the call into the command memory itself: an inlined copy of the NVN function, for
    // the console's driver)
    nvn::GetProcs().CommandBufferCallCommands(pCmd, handleCount, handles);
}

}  // namespace agl::lyr
