// The views' flags and depth biases
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

template <typename T>
void SetFlag(T& flags, T flag, bool isOn) {
    flags = isOn ? flags | flag : flags & ~flag;
}

void SetFlag(u16& flags, u16 flag, bool isOn) {
    flags = static_cast<u16>(isOn ? flags | flag : flags & ~flag);
}

void SetFlag(u8& flags, u8 flag, bool isOn) {
    flags = static_cast<u8>(isOn ? flags | flag : flags & ~flag);
}

}  // namespace

void ViewWorkEnd::UpdateMask() {
    if (!NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::Visualize)) return;
    mask = 0;
    if (NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::On)) {
        mask = Mask_On;
        if (NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::Unk1 | ViewWorkEndFlag::DefaultDebugBlock)) mask |= Mask_Unk17;
        if (NN_UTIL_HAS_ANY(flags, ViewWorkEndFlag::Unk2)) mask |= Mask_Unk18;
    }
    switch (mode) {
        case Mode_OneView:
            mask = 1u << (view & 31);
            break;
        case Mode_FromView:
            for (s32 i = view; i < ViewBits; ++i) mask |= 1u << i;
            break;
        case Mode_UpToView:
            for (s32 i = 0; i <= view; ++i) mask |= 1u << (i & 31);
            break;
        case Mode_AllViews:
            mask |= 0xffff;
            break;
        default:
            break;
    }
}

void RenderPipeline::UpdateViewBias(RmViewRecord& view) {
    SetFlag(view.vfxFlags, VfxDrawView::Flag_VfxEnabledB, NN_UTIL_HAS_ANY(flags3b14, PipelineFlag3b14::VfxB));
    SetFlag(view.vfxFlags, VfxDrawView::Flag_IncludeLastGroup, NN_UTIL_HAS_ANY(jobFlags3b15, PipelineFlag3b15::LastVfxGroup));
    SetFlag(view.flags, RmViewRecord::Flag_NoJobs, !NN_UTIL_HAS_ANY(flags3b14, PipelineFlag3b14::ViewJobs));
    SetFlag(view.flags, RmViewRecord::Flag_NoViewTests, !NN_UTIL_HAS_ANY(queueBuildFlags, QueueBuildFlag::ViewTests));
    SetFlag(view.flags, RmViewRecord::Flag_Unk3, NN_UTIL_HAS_ANY(view.pCameraHolder->layer3DFlags, agl::lyr::Layer3DFlag::Unk4));
    SetFlag(view.flags, RmViewRecord::Flag_Unk4, NN_UTIL_HAS_ANY(flags3b16, PipelineFlag3b16::Unk2));
    SetFlag(view.flags, RmViewRecord::Flag_ZPrePassOcclusionQuery, (pOptions->zPrePassOcclusionQuery & 1) != 0);
    SetFlag(view.flags, RmViewRecord::Flag_SamplesPassedQuery, (pOptions->samplesPassedQuery & 1) != 0);
    SetFlag(view.flags, RmViewRecord::Flag_ForwardSoftEdgeForceBlend, (pOptions->forwardSoftEdgeForceBlend & 1) != 0);
    if (pSnapshot != nullptr && pOptions->snapShot == 1) {
        SetCameraView(view, 4, pSnapshot->view, sead::ProjectionRoot::Of(pSnapshot->projection), pSnapshot->view, &NoCameraViewUserData);
    }

    for (s32 i = 0; i < 6; ++i) view.splitDistances[i] = pOptions->polygonOffsets[i].value;
    for (s32 i = 0; i < 8; ++i) view.unk4e8[i] = pOptions->depthShadowPolygonOffsets[i % 2].value;
    if (pProbes != nullptr && pProbeOptions->envCubeMap == 1) view.SetTexture(ProbeTextureSlot, pProbeTexture);
    if (pObject32f0 != nullptr) pObject32f0->BeginView(view);
    if (pListener != nullptr) pListener->OnViewEvent(RenderPipelineListener::Event_BiasesSet, *this, view);
}

void RenderPipeline::NotifyItemsChanged() {
    for (s32 i = 0; i < workItemCount; ++i) ppWorkItems[i]->OnItemsChanged(*this);
    if (pListener != nullptr) pListener->OnItemsChanged(*this);
}

void RenderPipeline::UpdateViewBiases() {
    SetFlag(flags3b14, PipelineFlag3b14::CameraCut, NN_UTIL_HAS_ANY(flags3b14, PipelineFlag3b14::NextCameraCut));
    if (pObject32f0 != nullptr) pObject32f0->UpdateMask();

    for (s32 i = 0; i < viewCount; ++i) {
        if ((pViews[i].flags54dc & RmViewRecord::Flag54dc_Phases) != 0) UpdateViewBias(pViews[i]);
    }
    if (NN_UTIL_HAS_ANY(jobFlags3b15, PipelineFlag3b15::ItemsChanged)) {
        NotifyItemsChanged();
        jobFlags3b15 = jobFlags3b15 & ~PipelineFlag3b15::ItemsChanged;
    }
    if (pListener != nullptr) pListener->OnFrameEvent(RenderPipelineListener::Event_BiasesSet, *this);
    flags3b1c = flags3b1c | PipelineFlag3b1c::BiasesSet;
}

}  // namespace gsys
