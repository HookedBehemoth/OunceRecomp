#pragma once

#include "agl/agl_DrawContext.h"
#include "nn/gfx/gfx_Enum.h"

namespace agl {

/// bind(stage, slot) for each stage a location word names
template <typename F>
void ForEachStage(u32 location, F&& bind) {
    constexpr s32 kNoSlot = -1;
    const s32 slot0 = static_cast<s8>(location);
    const s32 slot1 = static_cast<s8>(location >> LocationWord::kSlot1Shift);
    const s32 slot2 = static_cast<s8>(location >> LocationWord::kSlot2Shift);
    const auto bindSlot = [&](agl::ShaderStage stage, s32 slot) {
        if (slot != kNoSlot) bind(stage, slot);
    };
    switch (static_cast<LocationMode>(location >> LocationWord::kModeShift)) {
    case LocationMode::kGraphics:
        bindSlot(agl::ShaderStage::Vertex, slot0);
        bindSlot(agl::ShaderStage::Fragment, slot2);
        bindSlot(agl::ShaderStage::Geometry, slot1);
        break;
    case LocationMode::kMesh:
        bindSlot(agl::ShaderStage::Fragment, slot2);
        bindSlot(agl::ShaderStage::Task, slot0);
        bindSlot(agl::ShaderStage::Mesh, slot1);
        break;
    case LocationMode::kAllStages:
        for (const agl::ShaderStage stage : {agl::ShaderStage::Vertex, agl::ShaderStage::Fragment, agl::ShaderStage::Geometry,
                                             agl::ShaderStage::Compute, agl::ShaderStage::Task, agl::ShaderStage::Mesh}) {
            bindSlot(stage, slot0);
        }
        break;
    case LocationMode::kCompute:
        bindSlot(agl::ShaderStage::Compute, slot0);
        break;
    case LocationMode::kStage8:
        bindSlot(agl::ShaderStage::Stage8, slot0);
        break;
    }
}

}  // namespace agl
