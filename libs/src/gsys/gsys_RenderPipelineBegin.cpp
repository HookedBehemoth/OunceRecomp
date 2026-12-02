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

    if (pDeferredOptions->toneGateA != 1 || toneGateC != 1 || !(toneGateValue > 0.0f)) return;

    const bool wasForced = (flags2ee1 & Flag2ee1_ToneForced) != 0;
    if ((pPassConfig->flags & RenderPassConfig::Flag_ForceTone) != 0) {
        if (!wasForced) {
            flags2ee1 |= Flag2ee1_ToneForced;
            GetToneSettings(savedTone);
        }
        ToneSettings forced = savedTone;
        forced.mode = ForcedToneMode;
        forced.unk04 = Forced2800;
        SetToneSettings(forced);
    } else {
        const bool overrides = pOverride != nullptr && pOverride->HasToneGateValue();
        if (wasForced || overrides) {
            flags2ee1 &= static_cast<u8>(~Flag2ee1_ToneForced);
            if (overrides) {
                flags2ee1 |= Flag2ee1_ToneForced;
                toneGateValue = pOverride->GetEntry().toneGateValue;
            } else {
                toneGateValue = 1.0f;
            }
            SetToneSettings(savedTone);
        }
    }
    unk2a91 = (pDeferredOptions->unk940 & 1) != 0 ? 0 : pDeferredOptions->unk10c8 & 1;
}

void RenderPipeline::GetToneSettings(ToneSettings& settings) const {
    settings.mode = toneMode;
    settings.unk04 = unk2800;
    settings.unk08 = unk2820;
    settings.unk0c = unk2840;
    settings.unk10 = unk2860;
    settings.unk14 = unk2880;
    settings.unk18 = unk28a0;
    settings.unk1c = unk28c0;
    settings.unk20 = unk29c0;
    settings.unk24 = unk29e0;
}

void RenderPipeline::SetToneSettings(const ToneSettings& settings) {
    toneMode = settings.mode;
    unk2800 = settings.unk04;
    unk2820 = settings.unk08;
    unk2840 = settings.unk0c;
    unk2860 = settings.unk10;
    unk2880 = settings.unk14;
    unk28a0 = settings.unk18;
    unk28c0 = settings.unk1c;
    unk29c0 = settings.unk20;
    unk29e0 = settings.unk24;
}

}  // namespace gsys
