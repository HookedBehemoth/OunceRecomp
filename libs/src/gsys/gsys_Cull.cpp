// The view setup of the cull
#include "agl/agl_ViewCamera.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

void SetBit(u8& flags, s32 bit, bool isOn) {
    flags = static_cast<u8>(isOn ? flags | 1u << bit : flags & ~(1u << bit));
}

}  // namespace

u32 RenderPipeline::SetupCullView(const RmViewRecord& view) {
    const u32 index = cullViewCount++;
    ModelView& modelView = pQueueSets[index < queueSetCount ? index : 0];
    const DepthShadowParam& shadowParam = *shadowModule.pParam;
    const u32 viewBit = 1u << (view.viewSlot & 31u);

    modelView.viewIndex = view.viewSlot;
    modelView.layerMask = layerMask;
    for (s32 k = 0; k < ViewCameraCount; ++k) {
        modelView.ppCameras[k] = &GetCullCamera(view.pCameras[k]);
        modelView.ppCullVolumes[k] = &view.pCameras[k].volume;
    }
    const bool hasOwnNear = pOcclusionQuery != nullptr && pOptions->occlusionQuery != 0;
    modelView.nearFlagDepth = -(hasOwnNear ? view.nearFlagDepth : view.pCameras[0].frustum.farZ);
    modelView.viewDepthLimit = -view.viewDepthLimit;
    modelView.cullMaskBits = cullMask;
    modelView.pCameraRecords = view.pCameras;
    modelView.pMainProjection = &view.pCameras[0].frustum.projection.m[0][0];
    modelView.pOccluder = view.pCameras[0].pOccluder;

    const bool hasStaticShadow = NN_UTIL_HAS_ANY(shadowModule.flags, SunShadowModuleFlag::StaticDepthShadow) &&
                                 shadowParam.staticDepthShadow == 1 && (shadowModule.staticShadowFlags & 3) != 0;
    const bool hasShadow = shadowParam.createDepthShadow == 1 && shadowParam.depthShadow == 1;
    const bool isOn = (shadowModule.viewEnable & viewBit) != 0;
    modelView.cullBits = 0;
    if (hasStaticShadow) modelView.cullBits |= 1u << ModelViewCullBit::kMaskBit9Bit;
    if (hasShadow && shadowParam.maskedLightShadowOnly == 0 && isOn) {
        modelView.cullBits |= 1u << ModelViewCullBit::kCascadesBit | kModelCascadeBits;
    }
    const bool isMasked = hasShadow && (shadowParam.maskedLightShadowOnly & 1) == 0 && isOn && (shadowModule.viewMask & viewBit) != 0;
    const bool hasQueue5 = pDeferredOptions->zPrePass == 1 && (view.flags54dc & RmViewRecord::Flag54dc_ZPrePass) != 0 &&
                           modelView.queues[5].capacity >= 1 && (view.flags54dc & RmViewRecord::Flag54dc_Queue5) != 0;
    SetBit(modelView.flags, ModelViewFlag::kCascadeIndexBit, isMasked);
    SetBit(modelView.flags, ModelViewFlag::kViewDataBit7Bit, (view.flags54dc & RmViewRecord::Flag54dc_Unk7) != 0);
    SetBit(modelView.flags, ModelViewFlag::kSecondCameraBit, pReflection != nullptr && pProbeOptions->reflection == 1);
    SetBit(modelView.flags, ModelViewFlag::kRecordFlag5Bit, hasQueue5);

    for (RenderQueue& queue : modelView.queues) {
        queue.requiredMask = 0xffffffff;
        queue.presentMask = 0;
        queue.itemBits = 0;
        queue.registeredMask = 0;
        queue.recordCount = 0;
        queue.keyRecordCount = 0;
    }
    return index;
}

}  // namespace gsys
