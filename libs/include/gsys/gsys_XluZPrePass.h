#pragma once

#include "engine/engine_Boundary.h"
#include "agl/agl_DrawHolder.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderQueue.h"

namespace gsys {

/// The groups as a ModelView has them, with the flags behind them
struct XluZPrePassGroups {
    static constexpr u8 Flag_XluFirst = 1u << 0;   // the second queue's depth comes before the first one is drawn
    static constexpr u8 Flag_Bit33 = 1u << 1;      // into the pass flags (meaning U)

    MaterialGroupList list;
    u8 flags = 0;   // +0x38: ModelView::queueFlags
};
static_assert(NN_OFFSETOF(XluZPrePassGroups, flags) == 0x38);

/// Which of the cameras the models are drawn for
enum class XluZPrePassCamera : u32 { First = 0, Second = 1, Third = 2 };

/// The depth of a view's translucent models, one material group after the other (pass_xlu_zprepass). itemMask: the first
/// queue's records, and the second queue's of the last step
GUEST_REPLACE(pass_xlu_zprepass) void DrawXluZPrePass(const XluZPrePassGroups& groups, agl::DrawHolder& holder, RmViewRecord& view, u32 itemMask, bool isQuiet,
                     PassInlineArg* pInlineArg, XluZPrePassCamera camera);

}  // namespace gsys
