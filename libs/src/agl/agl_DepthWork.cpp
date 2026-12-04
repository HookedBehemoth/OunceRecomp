#include <cmath>

#include "agl/agl_OcclusionDepth.h"
#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "engine/engine_Virtual.h"

namespace agl {
namespace {

constexpr usize kVirtual_Invoke = 0;

}  // namespace

void DepthBufferEx::ReadDepthWork(u32 view) {
    flags10 &= static_cast<u16>(~Flag10_WorkCurrent);
    if ((flags08 & Flag08_ReadWork) == 0) return;

    workBlock.InvalidateCurrentCopy();
    workBlock.AskCpuRead(sizeof(DepthWorkData));
    const auto& data = *reinterpret_cast<const DepthWorkData*>(workBlock.GetCpuAddress() + workBlock.GetLayout()->pMembers[0].offset);
    if (frame - 2 == data.frame && (flags0d & Flag0d_WorkNotCurrent) == 0) flags10 |= Flag10_WorkCurrent;

    const f32 nearDepth = data.nearDepth;
    const f32 range = data.farDepth - nearDepth;
    const auto toDepth = [=](f32 fraction) { return std::fma(fraction, range, nearDepth); };
    const s32 count = static_cast<s32>(workSize[0] * workSize[1]);
    for (s32 i = 0; i < count; i++) {
        DepthWorkCell& cell = pWorkCells[static_cast<u32>(i) < workCellCount ? i : 0];
        for (s32 k = 0; k < 3; k++) cell.depths[k] = toDepth(data.cells[i].depths[k]);
    }
    for (s32 k = 0; k < 3; k++) workDepths[k] = toDepth(data.depths[k]);
    for (u32 i = 0; i < data.rangeCount; i++) workRanges[i] = toDepth(data.ranges[i]);
    workFrame = data.frame;

    void* pListener = workListener;
    if (!engine::HasVirtuals(pListener, engine::GetAddresses().pEmptyDepthListener)) {
        DepthWorkEvent event{this, view, 0, &data.nearDepth};
        if (engine::IsCheckRepeat() == 0) engine::CallVirtual<void>("depth_listener_tell", kVirtual_Invoke, pListener, &event);
    }
    workBlock.InvalidateCurrentCopy();
}

}  // namespace agl
