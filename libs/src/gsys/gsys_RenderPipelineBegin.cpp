// The frame's first step's parts: the queue build's start, the views' turns and the tone settings
#include "gsys/gsys_GeometryCulling.h"
#include "gsys/gsys_RenderPipeline.h"

namespace gsys {

void RenderPipeline::BeginQueueBuild(QueueBuildFlag flags) {
    // (the engine's two walks of the queue sets' items here, by flags3200 bits 7 and 1, keep nothing)
    flags3200 = flags3200 & ~PipelineCullFlag::TakesGroups;
    gatherCount = 0;
    cullViewCount = 0;

    const RenderPipeline& config = *pConfigPipeline;
    const RenderOptions& options = *config.pOptions;
    QueueBuildFlag build = flags & (QueueBuildFlag::ViewTests | QueueBuildFlag::Occluder);
    if (config.pOcclusionQuery != nullptr) {
        build = build | (static_cast<QueueBuildFlag>(options.occlusionQuery) & QueueBuildFlag::OcclusionQuery);
    }
    build = build | static_cast<QueueBuildFlag>(options.zPrePassOcclusionQuery << QueueBuildBit_ZPrePassOcclusionQuery);
    build = build | static_cast<QueueBuildFlag>(options.samplesPassedQuery << QueueBuildBit_SamplesPassedQuery);
    if (config.pGeometryCulling != nullptr &&
        NN_UTIL_HAS_ALL(config.pGeometryCulling->flags, GeometryCullingFlag::On)) {
        build = build | QueueBuildFlag::GeometryCulling;
    }
    if (NN_UTIL_HAS_ANY(flags3204, PipelineCullOption::SkipCascadeCalls)) build = build | QueueBuildFlag::SkipCascadeCalls;
    if (NN_UTIL_HAS_ANY(flags3204, PipelineCullOption::LodCount)) build = build | QueueBuildFlag::LodCount;
    if (NN_UTIL_HAS_ANY(flags3204, PipelineCullOption::CycleStep)) build = build | (flags & QueueBuildFlag::CycleStep);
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

    if (pDeferredOptions->filterAa != 1 || frameFilter.isOn != 1 || !(frameFilter.amount > 0.0f)) return;

    const bool wasForced = NN_UTIL_HAS_ANY(flags2ee1, PipelineOutputFlag::FilterForced);
    if (NN_UTIL_HAS_ANY(pPassConfig->flags, RenderPassConfigFlag::ForceTone)) {
        if (!wasForced) {
            flags2ee1 = flags2ee1 | PipelineOutputFlag::FilterForced;
            GetFrameFilterSettings(savedFrameFilter);
        }
        FrameFilterSettings forced = savedFrameFilter;
        forced.preset = ForcedFilterPreset;
        forced.quality = ForcedFilterQuality;
        SetFrameFilterSettings(forced);
    } else {
        const bool overrides = pOverride != nullptr && pOverride->HasToneGateValue();
        if (wasForced || overrides) {
            flags2ee1 = flags2ee1 & ~PipelineOutputFlag::FilterForced;
            if (overrides) {
                flags2ee1 = flags2ee1 | PipelineOutputFlag::FilterForced;
                frameFilter.amount = pOverride->GetEntry().toneGateValue;
            } else {
                frameFilter.amount = 1.0f;
            }
            SetFrameFilterSettings(savedFrameFilter);
        }
    }
    frameFilter.isGamma = (pDeferredOptions->hdr & 1) != 0 ? 0 : pDeferredOptions->linearLightingEnable & 1;
}

void RenderPipeline::GetFrameFilterSettings(FrameFilterSettings& settings) const {
    settings.preset = frameFilter.preset;
    settings.quality = frameFilter.quality;
    settings.subpixel = frameFilter.subpixel;
    settings.maxSpan = frameFilter.maxSpan;
    settings.spanMultiply = frameFilter.spanMultiply;
    settings.spanMinimum = frameFilter.spanMinimum;
    settings.reprojects = frameFilter.reprojects;
    settings.reprojectScale = frameFilter.reprojectScale;
    settings.depthMode = frameFilter.depthMode;
    settings.depthValue = frameFilter.depthValue;
}

void RenderPipeline::SetFrameFilterSettings(const FrameFilterSettings& settings) {
    frameFilter.preset = settings.preset;
    frameFilter.quality = settings.quality;
    frameFilter.subpixel = settings.subpixel;
    frameFilter.maxSpan = settings.maxSpan;
    frameFilter.spanMultiply = settings.spanMultiply;
    frameFilter.spanMinimum = settings.spanMinimum;
    frameFilter.reprojects = settings.reprojects;
    frameFilter.reprojectScale = settings.reprojectScale;
    frameFilter.depthMode = settings.depthMode;
    frameFilter.depthValue = settings.depthValue;
}

}  // namespace gsys
