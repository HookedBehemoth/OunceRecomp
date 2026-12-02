#pragma once

#include "agl/agl_OcclusionDepth.h"
#include "nn/types.h"
#include "nvn/nvn_Enum.h"

namespace gsys {

enum class CameraAlphaShape : u32 {
    kCylinder = 0,
    kShape1 = 1,
    kShape2 = 2,
    kBox = 3,
};

namespace CameraAlphaFlag {
constexpr u32 kDrawBit = 1u << 1;
}  // namespace CameraAlphaFlag

struct CameraAlphaInput {
    u32 flags = 0u;
    u32 depthCount = 0u;
    u32 colourCount = 0u;
    u32 width = 0u;
    u32 height = 0u;
    s32 viewportMode = 0;
    u32 barrierFlags = 0u;
};

struct CameraAlphaDrawState {
    bool depthTest = true;
    bool depthWrite = true;
    u8 cullMode = static_cast<u8>(nvn::Face::Back);   // the faces culled (nvn::Face)
    u32 colorWriteMask = nvn::ChannelMask_Rgba;
};

struct CameraAlphaPlan {
    u32 computeGroupsX = 1u;
    bool runDraws = false;
    u32 targetWidth = 1u;
    u32 targetHeight = 1u;
    agl::ViewportBounds viewport{};
    f32 clearColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    f32 clearDepth = 1.0f;
    u32 barrierBits = nvn::BarrierBits_OrderFragments | nvn::BarrierBits_InvalidateTexture;
    CameraAlphaDrawState depthPassState{};
    CameraAlphaDrawState colourPassState{};
};

CameraAlphaPlan BuildCameraAlphaPlan(const CameraAlphaInput& in);

}  // namespace gsys
