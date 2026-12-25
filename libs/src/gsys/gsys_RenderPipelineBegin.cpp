// The frame's first step's parts: the queue build's start, the views' turns and the tone settings
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

void RenderPipeline::BeginQueueBuild(u16 flags) {
    // (the engine's two walks of the queue sets' items here, by flags3200 bits 7 and 1, keep nothing)
    flags3200 &= ~Flag3200_Bit0;
    gatherCount = 0;
    unk3208 = 0;

    const RenderPipeline& config = *pConfigPipeline;
    const RenderOptions& options = *config.pOptions;
    u16 build = flags & (QueueBuildFlag_A | QueueBuildFlag_B);
    if (config.pObject3b70 != nullptr) build |= options.object3b70Update & QueueBuildFlag_Object3b70;
    build |= static_cast<u16>(options.queueBuildBit1 << QueueBuildBit_Option6a0);
    build |= static_cast<u16>(options.queueBuildBit2 << QueueBuildBit_Option6c0);
    if (config.pObject3b78 != nullptr &&
        (config.pObject3b78->flags & PipelineObject3b78::Flag_On) == PipelineObject3b78::Flag_On) {
        build |= QueueBuildFlag_Object3b78;
    }
    if ((flags3204 & Flag3204_QueueBuild6) != 0) build |= QueueBuildFlag_Unk6;
    if ((flags3204 & Flag3204_QueueBuild5) != 0) build |= QueueBuildFlag_Unk5;
    if ((flags3204 & Flag3204_TakesUnk7) != 0) build |= flags & QueueBuildFlag_Unk7;
    queueBuildFlags = build;
}

void RenderPipeline::BeginPostFrame(const FrameOverride* pOverride) {
    ++viewTurnFrame;
    for (s32 i = 0; i < viewTurnCount; ++i) {
        ViewTurn& turn = pViewTurns[i];
        if (viewTurnPeriod < 2 || turn.phase == ViewTurn::NoPhase) {
            turn.state = ViewTurn::State_EveryFrame;
        } else if (viewTurnFrame % viewTurnPeriod == turn.phase || turn.pPrevious == nullptr) {
            turn.state = ViewTurn::State_Turn;
        } else {
            turn.state = ViewTurn::State_Skipped;
        }
    }

    if (pDeferredOptions->toneGateA != 1 || frameFilter.isOn != 1 || !(frameFilter.amount > 0.0f)) return;

    const bool wasForced = (flags2ee1 & Flag2ee1_FilterForced) != 0;
    if ((pPassConfig->flags & RenderPassConfig::Flag_ForceTone) != 0) {
        if (!wasForced) {
            flags2ee1 |= Flag2ee1_FilterForced;
            GetFrameFilterSettings(savedFrameFilter);
        }
        FrameFilterSettings forced = savedFrameFilter;
        forced.preset = ForcedFilterPreset;
        forced.quality = ForcedFilterQuality;
        SetFrameFilterSettings(forced);
    } else {
        const bool overrides = pOverride != nullptr && pOverride->HasToneGateValue();
        if (wasForced || overrides) {
            flags2ee1 &= static_cast<u8>(~Flag2ee1_FilterForced);
            if (overrides) {
                flags2ee1 |= Flag2ee1_FilterForced;
                frameFilter.amount = pOverride->GetEntry().toneGateValue;
            } else {
                frameFilter.amount = 1.0f;
            }
            SetFrameFilterSettings(savedFrameFilter);
        }
    }
    frameFilter.isGamma = (pDeferredOptions->unk940 & 1) != 0 ? 0 : pDeferredOptions->unk10c8 & 1;
}

void RenderPipeline::GetFrameFilterSettings(FrameFilterSettings& settings) const {
    settings.preset = frameFilter.preset;
    settings.quality = frameFilter.quality;
    settings.subpixel = frameFilter.subpixel;
    settings.value7e8 = frameFilter.maxSpan;
    settings.edgeSpan = frameFilter.spanMultiply;
    settings.edgeScale = frameFilter.spanMinimum;
    settings.reprojects = frameFilter.reprojects;
    settings.reprojectScale = frameFilter.reprojectScale;
    settings.depthMode = frameFilter.depthMode;
    settings.depthValue = frameFilter.depthValue;
}

void RenderPipeline::SetFrameFilterSettings(const FrameFilterSettings& settings) {
    frameFilter.preset = settings.preset;
    frameFilter.quality = settings.quality;
    frameFilter.subpixel = settings.subpixel;
    frameFilter.maxSpan = settings.value7e8;
    frameFilter.spanMultiply = settings.edgeSpan;
    frameFilter.spanMinimum = settings.edgeScale;
    frameFilter.reprojects = settings.reprojects;
    frameFilter.reprojectScale = settings.reprojectScale;
    frameFilter.depthMode = settings.depthMode;
    frameFilter.depthValue = settings.depthValue;
}

}  // namespace gsys
