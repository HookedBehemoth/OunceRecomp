#include "gsys/gsys_CameraAlpha.h"

#include "nvn/nvn_Enum.h"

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
    plan.barrierBits = nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture;
    if ((in.barrierFlags & 2u) != 0u) plan.barrierBits |= nvn::BarrierBits_InvalidateL2Cache;

    plan.depthPassState.depthTest = true;
    plan.depthPassState.depthWrite = true;
    plan.depthPassState.cullMode = static_cast<u8>(nvn::Face::Back);
    plan.depthPassState.colorWriteMask = nvn::ChannelMask_Rgba;

    plan.colourPassState.depthTest = true;
    plan.colourPassState.depthWrite = false;
    plan.colourPassState.cullMode = static_cast<u8>(nvn::Face::None);
    plan.colourPassState.colorWriteMask = nvn::ChannelMask_G | nvn::ChannelMask_B | nvn::ChannelMask_A;
    return plan;
}

}  // namespace gsys
