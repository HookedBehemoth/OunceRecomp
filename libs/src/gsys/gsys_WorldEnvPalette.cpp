// The palettes of a frame: which the world asks for, and the blend to it.
#include "gsys/gsys_WorldEnv.h"
#include "gsys/gsys_WorldMgr.h"

namespace gsys {

namespace {

constexpr f32 SkippedStep = 0.1f;   // a frame, while the time goes fast

void DestroyUnlessBase(EnvValueSource* pSource, const EnvValueSource* pBase) {
    if (pSource != nullptr && pSource != pBase) DestroyEnvValueSource(pSource);
}

}  // namespace

void SceneEnvValues::Load(EnvValueSource** ppSource, const EnvPaletteName& name) {
    DestroyUnlessBase(*ppSource, pBase);
    EnvValueSource* pSource = name.IsSet() ? CreateEnvValueSource(name, pHeap) : pBase;
    *ppSource = pSource != nullptr ? pSource : pBase;
}

/// The next settings become the previous ones, the name's the next ones
void SceneEnvValues::Push(const EnvPaletteName& name) {
    EnvValueSource* pSource = name.IsSet() ? CreateEnvValueSource(name, pHeap) : pBase;
    DestroyUnlessBase(pPrevious, pBase);
    pPrevious = pNext;
    previousName = nextName;
    pNext = pSource != nullptr ? pSource : pBase;
    nextName = name;
}

void SceneEnvValues::BlendByWeight(const EnvPaletteRequest& request) {
    if (!(nextName == request.palette)) {
        Load(&pNext, request.palette);
        nextName = request.palette;
    }
    if (!(previousName == request.previousPalette)) {
        Load(&pPrevious, request.previousPalette);
        previousName = request.previousPalette;
    }
    blend = request.weight;
}

void SceneEnvValues::BlendBySpeed(const EnvPaletteRequest& request) {
    if (blend >= 1.0f) {
        if (nextName == request.palette) return;
        Push(request.palette);
        blend = jumps == 1 ? 1.0f : 0.0f;
        return;
    }
    if (jumps & 1) {
        if (!(nextName == request.palette)) Push(request.palette);
        blend = 1.0f;
        return;
    }
    if (previousName == request.palette) {
        Push(request.palette);
        blend = 1.0f - blend;
    }
    const f32 step = request.isSkipped & 1 ? SkippedStep : GetEnvPaletteStep(request.speed);
    blend = StepTowards(blend, 1.0f, request.frames * step);
}

void SceneEnvValues::Update(const EnvPaletteRequest& request) {
    if (pBase == nullptr) return;
    jumps = request.areaLayer.name.IsSet() ? request.jumpsWithArea : request.jumps;
    if (request.weight >= 0.0f) {
        BlendByWeight(request);
    } else {
        BlendBySpeed(request);
    }
    UpdateEnvValueSources(*this, request);
}

void WorldEnv::SelectPalette(EnvPaletteRequest* pRequest, const WorldEnvOverride& override) {
    const WorldEnvOverrideFlag asked = override.flags;
    const EnvPaletteName& ofEvent = state.pEvent->palette;
    const EnvPaletteName& ofManager = s_pWorldMgr->palette;
    if (ofEvent.IsSet() || ofManager.IsSet()) {
        pRequest->palette = ofEvent.IsSet() ? ofEvent : ofManager;
        pRequest->jumps = 1;
        flagsCf8 = flagsCf8 | WorldEnvFlag::EventPalette;
    } else if (override.actorPalette.IsSet()) {
        pRequest->palette = override.actorPalette;
        pRequest->speed = override.paletteSpeed;
    } else if (override.regionPalette.IsSet()) {
        pRequest->palette = override.regionPalette;
        if (override.regionWeight >= 0.0f && override.regionPalette2.IsSet()) {
            pRequest->previousPalette = override.regionPalette2;
            pRequest->weight = override.regionWeight;
        }
        pRequest->speed = override.paletteSpeed;
    } else if (NN_UTIL_HAS_ANY(asked, WorldEnvOverrideFlag::Palette | WorldEnvOverrideFlag::WeightedPalette)) {
        const WorldEnvOverride::Palette& palette =
            NN_UTIL_HAS_ANY(asked, WorldEnvOverrideFlag::Palette) ? override.palette : override.weightedPalette;
        pRequest->palette = palette.name;
        pRequest->weight = palette.weight;
        pRequest->holdsLayers = 1;
    } else if (NN_UTIL_HAS_ANY(asked, WorldEnvOverrideFlag::AreaPalette)) {
        if (override.areaPalette.IsSet()) {
            pRequest->palette = override.areaPalette;
        } else if (override.areaPalette2.IsSet()) {
            pRequest->palette = override.areaPalette2;
        }
        pRequest->speed = override.areaPaletteSpeed;
    } else {
        pRequest->palette = EnvPaletteName{};
        pRequest->speed = paletteSpeeds[PaletteSpeedIndex_Palette];
    }
    paletteSpeeds[PaletteSpeedIndex_Palette] = pRequest->speed;
}

void WorldEnv::SelectAreaLayer(EnvPaletteRequest* pRequest, const WorldEnvOverride& override) {
    EnvPaletteLayer& layer = pRequest->areaLayer;
    if (state.pEvent->areaLayer.IsSet()) {
        layer.name = state.pEvent->areaLayer;
        pRequest->jumps = 1;
        flagsCf8 = flagsCf8 | WorldEnvFlag::EventAreaLayer;
    } else if (NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::AreaLayer)) {
        layer = override.areaLayer;
        pRequest->holdsLayers = 1;
    } else {
        layer.speed = paletteSpeeds[PaletteSpeedIndex_AreaLayer];
    }
}

void WorldEnv::SelectFirstLayer(EnvPaletteRequest* pRequest, const WorldEnvOverride& override) const {
    if (!NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::FirstLayer)) return;
    pRequest->firstLayer = override.firstLayer;
    pRequest->holdsLayers = 1;
}

void WorldEnv::SelectEventLayer(EnvPaletteRequest* pRequest, const WorldEnvOverride& override) {
    EnvPaletteLayer& layer = pRequest->eventLayer;
    if (state.pEvent->eventLayer.IsSet()) {
        layer.name = state.pEvent->eventLayer;
        pRequest->jumpsEventLayer = 1;
        flagsCf8 = flagsCf8 | WorldEnvFlag::EventLayer;
    } else if (NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::EventLayer)) {
        layer = override.eventLayer;
        pRequest->holdsLayers = 1;
    } else if (s_pJobPalettePath != nullptr && s_pJobPalettePath[0] != '\0') {
        layer.name.SetFromPath(s_pJobPalettePath);
        layer.speed = EnvPaletteSpeed::Frames90;
    } else {
        layer.speed = paletteSpeeds[PaletteSpeedIndex_EventLayer];
    }
    paletteSpeeds[PaletteSpeedIndex_EventLayer] = layer.speed;
}

void WorldEnv::SelectLocalLayer(EnvPaletteRequest* pRequest, const WorldEnvOverride& override) {
    EnvPaletteLayer& layer = pRequest->localLayer;
    if (state.pEvent->localLayer.IsSet()) {
        layer.name = state.pEvent->localLayer;
        pRequest->jumpsLocalLayer = 1;
        flagsCf8 = flagsCf8 | WorldEnvFlag::EventLocalLayer;
    } else if (NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::ActorLayer)) {
        layer.name = override.actorLayer;
        layer.speed = override.actorLayerSpeed;
    } else if (NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::NoLocalLayer)) {
        layer.speed = override.actorLayerSpeed;
    } else if (NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::LocalLayer)) {
        layer = override.localLayer;
        pRequest->holdsLayers = 1;
    } else {
        layer.speed = paletteSpeeds[PaletteSpeedIndex_LocalLayer];
    }
    paletteSpeeds[PaletteSpeedIndex_LocalLayer] = layer.speed;
}

void WorldEnv::SelectPalettes(const WorldEnvOverride& override) {
    constexpr WorldEnvFlag EventFlags =
        WorldEnvFlag::EventPalette | WorldEnvFlag::EventAreaLayer | WorldEnvFlag::EventLocalLayer |
        WorldEnvFlag::EventLayer;
    EnvPaletteRequest request;
    request.timeOfDay = state.timeOfDay;
    request.frames = state.frame.frames;
    request.palette = palette;
    request.isSkipped = state.isSkipped;
    request.unk71e = state.isTimeSet;
    request.jumpsEventLayer = state.isReset;
    request.jumpsLocalLayer = state.isReset;
    request.jumps = (state.isReset & 1) || NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::JumpsPalette);
    if (NN_UTIL_HAS_ANY(flagsCf8, EventFlags)) {
        // (the frame after an event's)
        request.jumps = 1;
        flagsCf8 = flagsCf8 & ~EventFlags;
    }

    SelectPalette(&request, override);
    SelectAreaLayer(&request, override);
    SelectFirstLayer(&request, override);
    if (state.wasReset == 1 && (request.areaLayer.hasWeight & 1)) request.jumps = 0;
    paletteSpeeds[PaletteSpeedIndex_AreaLayer] = request.areaLayer.speed;
    SelectEventLayer(&request, override);
    SelectLocalLayer(&request, override);

    if (state.isSkipped == 1 && request.speed < EnvPaletteSpeed::Frames90) {
        request.speed = EnvPaletteSpeed::Frames90;
    } else if (request.speed == EnvPaletteSpeed::Now) {
        request.jumps = 1;
    }
    if (request.areaLayer.speed == EnvPaletteSpeed::Now) request.jumpsWithArea = 1;
    if (request.localLayer.speed == EnvPaletteSpeed::Now) request.jumpsLocalLayer = 1;
    if (request.eventLayer.speed == EnvPaletteSpeed::Now) request.jumpsEventLayer = 1;
    request.jumpsLocalLayers = NN_UTIL_HAS_ANY(override.flags, WorldEnvOverrideFlag::JumpsLocalLayers);
    values.Update(request);
}

}  // namespace gsys
