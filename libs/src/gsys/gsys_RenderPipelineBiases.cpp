// The views' flags and depth biases
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

namespace {

void SetFlag(u16& flags, u16 flag, bool isOn) {
    flags = static_cast<u16>(isOn ? flags | flag : flags & ~flag);
}

void SetFlag(u8& flags, u8 flag, bool isOn) {
    flags = static_cast<u8>(isOn ? flags | flag : flags & ~flag);
}

}  // namespace

void ViewWorkEnd::UpdateMask() {
    if ((flags & Flag_NoFrameOverride) == 0) return;
    mask = 0;
    if ((flags & Flag_On) != 0) {
        mask = Mask_On;
        if ((flags & (Flag_Unk1 | Flag_Unk9)) != 0) mask |= Mask_Unk17;
        if ((flags & Flag_Unk2) != 0) mask |= Mask_Unk18;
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
    SetFlag(view.vfxFlags, VfxDrawView::Flag_VfxEnabledB, (flags3b14 & Flag3b14_VfxB) != 0);
    SetFlag(view.vfxFlags, VfxDrawView::Flag_IncludeLastGroup, (jobFlags3b15 & Flag3b15_LastVfxGroup) != 0);
    SetFlag(view.flags, RmViewRecord::Flag_NoJobs, (flags3b14 & Flag3b14_ViewJobs) == 0);
    SetFlag(view.flags, RmViewRecord::Flag_NoQueueBuildA, (queueBuildFlags & QueueBuildFlag_A) == 0);
    SetFlag(view.flags, RmViewRecord::Flag_Unk3, NN_UTIL_HAS_ANY(view.pCameraHolder->layer3DFlags, agl::lyr::Layer3DFlag::Unk4));
    SetFlag(view.flags, RmViewRecord::Flag_Unk4, (flags3b16 & Flag3b16_Unk2) != 0);
    SetFlag(view.flags, RmViewRecord::Flag_Option6a0, (pOptions->queueBuildBit1 & 1) != 0);
    SetFlag(view.flags, RmViewRecord::Flag_Option6c0, (pOptions->queueBuildBit2 & 1) != 0);
    SetFlag(view.flags, RmViewRecord::Flag_Unk8, (pOptions->option1548 & 1) != 0);
    if (pObject3b68 != nullptr && pOptions->object3b68On == 1) {
        SetCameraView(view, 4, pObject3b68->view, pObject3b68->projection, pObject3b68->view, GetCameraViewUserData());
    }

    for (s32 i = 0; i < 6; ++i) view.splitDistances[i] = pOptions->depthBiases[i].value;
    for (s32 i = 0; i < 8; ++i) view.unk4e8[i] = pOptions->otherDepthBias[i % 2].value;
    if (pProbes != nullptr && pProbeOptions->probeJobs == 1) view.SetTexture(ProbeTextureSlot, pProbeTexture);
    if (pObject32f0 != nullptr) pObject32f0->BeginView(view);
    if (pListener != nullptr) pListener->OnViewEvent(RenderPipelineListener::Event_BiasesSet, *this, view);
}

void RenderPipeline::NotifyItemsChanged() {
    for (s32 i = 0; i < workItemCount; ++i) ppWorkItems[i]->OnItemsChanged(*this);
    if (pListener != nullptr) pListener->OnItemsChanged(*this);
}

void RenderPipeline::UpdateViewBiases() {
    SetFlag(flags3b14, Flag3b14_Unk2, (flags3b14 & Flag3b14_Unk1) != 0);
    if (pObject32f0 != nullptr) pObject32f0->UpdateMask();

    for (s32 i = 0; i < viewCount; ++i) {
        if ((pViews[i].flags54dc & RmViewRecord::Flag54dc_Phases) != 0) UpdateViewBias(pViews[i]);
    }
    if ((jobFlags3b15 & Flag3b15_ItemsChanged) != 0) {
        NotifyItemsChanged();
        jobFlags3b15 &= static_cast<u8>(~Flag3b15_ItemsChanged);
    }
    if (pListener != nullptr) pListener->OnFrameEvent(RenderPipelineListener::Event_BiasesSet, *this);
    flags3b1c |= Flag3b1c_BiasesSet;
}

}  // namespace gsys
