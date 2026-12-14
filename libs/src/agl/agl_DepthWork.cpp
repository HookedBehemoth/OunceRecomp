
#include "agl/agl_OcclusionDepth.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "nn/util/util_Math.h"

namespace agl {

void DepthBufferEx::ReadDepthWork(u32 view) {
    flags10 = flags10 & ~ReadFlag::WorkCurrent;
    if (!NN_UTIL_HAS_ANY(flags08, Flag::ReadWork)) return;

    workBlock.InvalidateCurrentCopy();
    workBlock.AskCpuRead(sizeof(DepthWorkData));
    const auto& data = *reinterpret_cast<const DepthWorkData*>(workBlock.GetCpuAddress() + workBlock.GetLayout()->pMembers[0].offset);
    if (frame - 2 == data.frame && !NN_UTIL_HAS_ANY(flags0d, TargetFlag::WorkNotCurrent)) flags10 = flags10 | ReadFlag::WorkCurrent;

    const f32 nearDepth = data.nearDepth;
    const f32 range = data.farDepth - nearDepth;
    const auto toDepth = [=](f32 fraction) { return nn::util::math::fma(fraction, range, nearDepth); };
    const s32 count = static_cast<s32>(workSize[0] * workSize[1]);
    for (s32 i = 0; i < count; i++) {
        DepthWorkCell& cell = pWorkCells[static_cast<u32>(i) < workCellCount ? i : 0];
        for (s32 k = 0; k < 3; k++) cell.depths[k] = toDepth(data.cells[i].depths[k]);
    }
    for (s32 k = 0; k < 3; k++) workDepths[k] = toDepth(data.depths[k]);
    for (u32 i = 0; i < data.rangeCount; i++) workRanges[i] = toDepth(data.ranges[i]);
    workFrame = data.frame;

    if (workListener.IsNoDummy()) {
        DepthWorkEvent event{this, view, 0, &data.nearDepth};
        workListener.Invoke(&event);
    }
    workBlock.InvalidateCurrentCopy();
}

}  // namespace agl
