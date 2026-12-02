#include "gsys/gsys_EnvBaseSource.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>

namespace gsys {

namespace {

constexpr f32 HoldFrames = 3.0f;
constexpr f32 LeastAreaWeight = 0.01f;

struct AreaKind : EnvPaletteChannel::Kind {
    bool Load(EnvPaletteHandle* pHandle, const sead::SafeString& name) const override {
        return LoadAreaPalette(pHandle, name);
    }
};

struct EventKind : EnvPaletteChannel::Kind {
    bool Load(EnvPaletteHandle* pHandle, const sead::SafeString& name) const override {
        return LoadEventPalette(pHandle, name);
    }
};

struct LocalKind : EnvPaletteChannel::Kind {
    bool Load(EnvPaletteHandle* pHandle, const sead::SafeString& name) const override {
        return LoadLocalPalette(pHandle, name);
    }
    f32 GetSpeedScale() const override { return GetLocalBlendSpeedScale(); }
    f32 AdjustBlend(f32 before, f32 after) const override { return AdjustLocalBlend(before, after); }
};

}  // namespace

f32 GetEnvPaletteStep(EnvPaletteSpeed speed) {
    constexpr f32 Steps[] = {1.0f / 1200.0f, 1.0f / 600.0f, 1.0f / 300.0f, 1.0f / 90.0f, 1.0f / 30.0f, 1.0f};
    const u32 index = static_cast<u32>(speed);
    return Steps[index < std::size(Steps) ? index : 0];
}

f32 StepTowards(f32 value, f32 target, f32 step) {
    if (value < target) {
        const f32 next = value + step;
        return next >= target || next < value ? target : next;
    }
    if (value > target) {
        const f32 next = value - step;
        return next <= target || value < next ? target : next;
    }
    return value;
}

void EnvLayerName::SetFromPath(const char* pPath) {
    if (*pPath == '\0') {
        Clear();
        return;
    }
    type = 1;
    const char* pSlash = std::strrchr(pPath, '/');
    const char* pName = pSlash != nullptr ? pSlash + 1 : pPath;
    const char* pDot = std::strchr(pName, '.');
    const usize length = pDot != nullptr ? static_cast<usize>(pDot - pName) : std::strlen(pName);
    name.copy(pName, static_cast<s32>(length));
}

EnvBaseRequest::EnvBaseRequest(const EnvPaletteRequest& request)
    : areaLayer(request.areaLayer),
      firstLayer(request.firstLayer),
      eventLayer(request.eventLayer),
      localLayer(request.localLayer),
      timeOfDay(request.timeOfDay),
      frames(request.frames),
      jumps(request.jumps),
      jumpsEventLayer(request.jumpsEventLayer),
      jumpsLocalLayer(request.jumpsLocalLayer),
      isSkipped(request.isSkipped),
      holdsLayers(request.holdsLayers),
      unk4cd(request.unk71e),
      jumpsLocalLayers(request.jumpsLocalLayers) {}

/// A layer asked for by the frame's overrides counts when it was asked for a while
bool EnvPaletteChannel::IsHeld(const EnvLayerName& name, bool holds, f32 holdFrames) {
    if (holds && name == lastName) {
        previousHoldTime = holdTime;
        holdTime += holdFrames * holdSpeed;
        return holdTime > std::numeric_limits<f32>::epsilon();
    }
    lastName = name;
    holdTime = HoldFrames;
    previousHoldTime = HoldFrames;
    holdSpeed = -1.0f;
    return holds;
}

void EnvPaletteChannel::Swap() {
    previous = current;
    current = (current + 1) % PaletteCount;
}

void EnvPaletteChannel::Push(const Kind& kind, const EnvLayerName& name) {
    Swap();
    names[current] = name;
    EnvPaletteHandle* pHandle = &palettes[current];
    if (!name.name.isEmpty() && kind.Load(pHandle, name.name)) return;
    ReleasePalette(pHandle);
    names[current].Clear();
}

void EnvPaletteChannel::Update(const Kind& kind, const EnvPaletteLayer& layer, bool holds, bool jumps, f32 frames,
                               f32 holdFrames) {
    if (IsHeld(layer.name, holds, holdFrames)) return;
    const EnvLayerName& name = layer.name.IsSet() ? layer.name : defaultName;
    const f32 newStep = GetEnvPaletteStep(layer.speed);
    if (blend >= 1.0f) {
        if (names[current] == name) return;
        Push(kind, name);
        step = newStep;
        blend = layer.hasWeight ? layer.weight : 0.0f;
        return;
    }
    if (names[previous] == name) {
        Swap();
        blend = layer.hasWeight ? layer.weight : 1.0f - blend;
    }
    if (jumps) blend = 1.0f;
    if (layer.hasWeight) {
        blend = layer.weight;
        return;
    }
    const f32 speed = (usesNewStep ? newStep : step) * kind.GetSpeedScale();
    blend = kind.AdjustBlend(blend, StepTowards(blend, 1.0f, speed * frames));
}

/// The last one whose flag is set
void EnvBaseSource::SelectLocalChannel() {
    localIndex = 0;
    for (s32 i = 0; i < LocalChannelCount; i++) {
        const u32 hash = localChannels[i].flagHash;
        if (hash != 0 && GetGameFlag(hash)) localIndex = static_cast<u8>(i);
    }
}

void EnvBaseSource::UpdateFirstPalette(const EnvLayerName& name, f32 areaWeight) {
    if (!name.IsSet()) {
        if (firstPalette.IsLoaded() && areaWeight <= LeastAreaWeight) ReleasePalette(&firstPalette);
        return;
    }
    if (firstPalette.IsLoaded()) {
        const char* pLoaded = GetPaletteName(firstPalette);
        if (pLoaded != nullptr && name.name.isEqual(sead::SafeString(pLoaded))) return;
    }
    if (!LoadAreaPalette(&firstPalette, name.name) && firstPalette.pResource != nullptr) ReleasePalette(&firstPalette);
}

void EnvBaseSource::SetWeatherFlags(u32* pFlags) const {
    constexpr struct {
        s32 index;
        u32 flag;
    } Groups[] = {{9, WeatherFlag_Event9}, {10, WeatherFlag_EventA}, {11, WeatherFlag_EventB}};
    for (const auto& group : Groups) {
        if (HasEventPaletteGroup(eventChannel.palettes[eventChannel.current], group.index)) {
            *pFlags |= group.flag;
        } else {
            *pFlags &= ~group.flag;
        }
    }
}

void EnvBaseSource::Update(const EnvBaseRequest& request, const EnvBaseGlobals& globals) {
    SelectLocalChannel();
    UpdateFirstPalette(request.firstLayer.name, globals.areaWeight);
    const bool holds = request.holdsLayers == 1;
    const auto update = [&](EnvPaletteChannel& channel, const EnvPaletteChannel::Kind& kind,
                            const EnvPaletteLayer& layer, bool jumps) {
        channel.Update(kind, layer, holds, jumps, request.frames, globals.holdFrames);
    };
    update(areaChannel, AreaKind{}, request.areaLayer, request.areaLayer.speed == EnvPaletteSpeed::Now);
    update(eventChannel, EventKind{}, request.eventLayer, request.jumpsEventLayer != 0);
    EnvLocalChannel& local = localChannels[localIndex < LocalChannelCount ? localIndex : 0];
    update(local.channel, LocalKind{}, request.localLayer, request.jumpsLocalLayer != 0);
    if (globals.pWeatherFlags != nullptr) SetWeatherFlags(globals.pWeatherFlags);
    UpdateEnvBaseTime(*this, request);
}

}  // namespace gsys
