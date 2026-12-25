// The sun shadow's start of a view in the frame

#include "gsys/gsys_Env.h"
#include "gsys/gsys_SunShadow.h"
#include "nn/util/util_MinMax.h"
#include "nn/util/util_BitUtil.h"

namespace gsys {

namespace {

constexpr s32 kMinMapSize = 0x20;

/// A part of the full map size: whole multiples of 8, at least kMinMapSize
s32 ScaleMapSize(s32 fullSize, f32 scale) {
    const s32 size = static_cast<s32>(scale * static_cast<f32>(fullSize));
    if (size < kMinMapSize) return kMinMapSize;
    return nn::util::AlignUp(nn::util::Min(size, fullSize), 8);
}

}  // namespace

void SunShadowModule::BeginView(const RmViewRecord& view, const f32 (&targetRect)[4]) {
    const DepthShadowParam& param = *pParam;
    if (param.createDepthShadow != 1 || param.depthShadow != 1 || (param.maskedLightShadowOnly & 1) != 0) return;
    const u32 slot = view.viewSlot;
    if ((viewEnable >> (slot & 31) & 1) == 0) return;

    if (!NN_UTIL_HAS_ANY(flags, SunShadowModuleFlag::FixedMapSize)) {
        const f32 scale = nn::util::Max(1.0f / static_cast<f32>(param.baseResoWidth) * (targetRect[2] - targetRect[0]),
                                   1.0f / static_cast<f32>(param.baseResoHeight) * (targetRect[3] - targetRect[1]));
        SunShadow& shadow = pShadows[slot < shadowCount ? slot : 0];
        shadow.target.mapWidth = ScaleMapSize(param.texWidth, scale);
        shadow.target.mapHeight = ScaleMapSize(param.texHeight, scale);
    }

    if ((overrideEnable & 1) == 0) return;
    const bool isShadowView = overrideShadowView == static_cast<s32>(slot);
    const bool isMaskView = overrideMaskView == static_cast<s32>(slot);
    splitOffset = 0.0f;
    if (!isShadowView && !isMaskView) return;
    if (isShadowView) pOverrideA = &view.pCameras[0].frustum;
    if (isMaskView) pOverrideB = &view.pCameras[0].frustum;
    if (pOverrideA == nullptr || pOverrideB == nullptr) return;
    CalcMiddleFrustum(overrideFrustum, *pOverrideA, *pOverrideB);
    splitOffset = overrideFrustum.nearZ - pOverrideA->nearZ;
}

}  // namespace gsys
