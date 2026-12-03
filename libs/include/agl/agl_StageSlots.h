#pragma once

#include "agl/agl_DrawContext.h"
#include "nvn/nvn_Enum.h"

namespace agl {

/// bind(stage, slot) for each stage a location word names
template <typename F>
void ForEachStage(u32 location, F&& bind) {
    constexpr s32 kNoSlot = -1;
    const s32 slot0 = static_cast<s8>(location);
    const s32 slot1 = static_cast<s8>(location >> LocationWord::kSlot1Shift);
    const s32 slot2 = static_cast<s8>(location >> LocationWord::kSlot2Shift);
    const auto bindSlot = [&](nvn::ShaderStage stage, s32 slot) {
        if (slot != kNoSlot) bind(stage, slot);
    };
    switch (static_cast<LocationMode>(location >> LocationWord::kModeShift)) {
    case LocationMode::kGraphics:
        bindSlot(nvn::ShaderStage::Vertex, slot0);
        bindSlot(nvn::ShaderStage::Fragment, slot2);
        bindSlot(nvn::ShaderStage::Geometry, slot1);
        break;
    case LocationMode::kMesh:
        bindSlot(nvn::ShaderStage::Fragment, slot2);
        bindSlot(nvn::ShaderStage::Task, slot0);
        bindSlot(nvn::ShaderStage::Mesh, slot1);
        break;
    case LocationMode::kAllStages:
        for (const nvn::ShaderStage stage : {nvn::ShaderStage::Vertex, nvn::ShaderStage::Fragment, nvn::ShaderStage::Geometry,
                                             nvn::ShaderStage::Compute, nvn::ShaderStage::Task, nvn::ShaderStage::Mesh}) {
            bindSlot(stage, slot0);
        }
        break;
    case LocationMode::kCompute:
        bindSlot(nvn::ShaderStage::Compute, slot0);
        break;
    case LocationMode::kStage8:
        bindSlot(nvn::ShaderStage::Stage8, slot0);
        break;
    }
}

}  // namespace agl
