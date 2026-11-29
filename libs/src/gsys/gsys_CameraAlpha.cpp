#include "gsys/gsys_CameraAlpha.h"

namespace gsys {

CameraAlphaPlan BuildCameraAlphaPlan(const CameraAlphaInput& in) {
    CameraAlphaPlan plan{};
    plan.computeGroupsX = 1u;
    if ((in.flags & CameraAlphaFlag::kDrawBit) == 0u || in.depthCount == 0u || in.colourCount == 0u) {
        return plan;
    }

    plan.runDraws = true;
    const agl::TargetSize sz = agl::CalcTargetDimensions(static_cast<u16>(in.width),
                                                         static_cast<u16>(in.height), 1u, 0u);
    plan.targetWidth = sz.width;
    plan.targetHeight = sz.height;
    plan.viewport = agl::CalcViewportBounds(static_cast<f32>(sz.width), static_cast<f32>(sz.height),
                                            in.viewportMode);
    plan.clearColor[0] = 1.0f;
    plan.clearColor[1] = 1.0f;
    plan.clearColor[2] = 1.0f;
    plan.clearColor[3] = 1.0f;
    plan.clearDepth = 1.0f;
    plan.barrierBits = (in.barrierFlags & 2u) != 0u ? 0x112u : 0x12u;

    plan.depthPassState.depthTest = true;
    plan.depthPassState.depthWrite = true;
    plan.depthPassState.cullMode = 2u;
    plan.depthPassState.colorWriteMask = 0xfu;

    plan.colourPassState.depthTest = true;
    plan.colourPassState.depthWrite = false;
    plan.colourPassState.cullMode = 0u;
    plan.colourPassState.colorWriteMask = 0xeu;
    return plan;
}

}  // namespace gsys
