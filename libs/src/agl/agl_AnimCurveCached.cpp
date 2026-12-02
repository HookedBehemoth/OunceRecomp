#include <cmath>

#include "agl/agl_DrawContext.h"

namespace agl {

namespace {

/// The units of the keys' frames: from and to frames of the curve
struct FloatFrames {
    using Key = f32;
    f32 FromFrame(f32 frame) const { return frame; }
    f32 ToFrame(f32 key) const { return key; }
};

struct FixedFrames {
    using Key = s16;
    static constexpr f32 Scale = 32.0f;
    s32 FromFrame(f32 frame) const { return static_cast<s32>(std::floor(frame * Scale)); }
    f32 ToFrame(s16 key) const { return static_cast<f32>(key) / Scale; }
};

struct ByteFrames {
    using Key = u8;
    s32 FromFrame(f32 frame) const { return static_cast<s32>(frame); }
    f32 ToFrame(u8 key) const { return static_cast<f32>(key); }
};

/// Frames from the curve's start, in the curve's frame scale
template <typename T>
struct ScaledFrames {
    using Key = T;
    const ResAnimCurve& curve;
    s32 FromFrame(f32 frame) const { return static_cast<s32>(std::floor((frame - curve.startFrame) / curve.frameScale)); }
    f32 ToFrame(T key) const { return curve.startFrame + curve.frameScale * static_cast<f32>(key); }
};

s32 GuessKey(f32 fromFirst, f32 length, u16 keyCount) { return static_cast<s32>(fromFirst * static_cast<f32>(keyCount) / length); }
s32 GuessKey(s32 fromFirst, s32 length, u16 keyCount) { return length != 0 ? fromFirst * keyCount / length : 0; }

void SetKey(CurveCache& cache, s32 key, f32 start, f32 end) {
    cache.key = key;
    cache.start = start;
    cache.end = end;
}

/// The key a frame follows, into the cache; its value is not known yet
template <typename Unit>
void FindKey(const ResAnimCurve& curve, CurveCache& cache, f32 frame, const Unit& unit) {
    const auto* pFrames = static_cast<const typename Unit::Key*>(curve.pFrames);
    const s32 last = curve.keyCount - 1;
    const auto target = unit.FromFrame(frame);
    const bool hadKey = cache.valid == 1;
    cache.valid = 0;
    if (pFrames[last] <= target) {
        const f32 start = unit.ToFrame(pFrames[last]);
        return SetKey(cache, last, start, start + 1.0f);
    }

    // the neighbour of the key found before
    if (hadKey) {
        const s32 key = cache.key;
        if (pFrames[key] < target) {
            if (key < last && target < pFrames[key + 2]) return SetKey(cache, key + 1, cache.end, unit.ToFrame(pFrames[key + 2]));
        } else if (key > 0 && pFrames[key - 1] <= target) {
            return SetKey(cache, key - 1, unit.ToFrame(pFrames[key - 1]), cache.start);
        }
    }

    // from where it would be among evenly spaced keys
    s32 key = GuessKey(target - pFrames[0], pFrames[last] - pFrames[0], curve.keyCount);
    if (key >= curve.keyCount) return SetKey(cache, last, curve.endFrame, curve.endFrame + 1.0f);
    if (target < pFrames[key]) {
        do --key;
        while (target < pFrames[key]);
    } else {
        while (pFrames[key + 1] <= target) ++key;
    }
    SetKey(cache, key, unit.ToFrame(pFrames[key]), unit.ToFrame(pFrames[key + 1]));
}

void UpdateKey(const ResAnimCurve& curve, CurveCache& cache, f32 frame) {
    if (frame >= cache.start && frame < cache.end) return;
    switch (curve.GetFrameType()) {
    case ResAnimCurve::FrameType_Float:
        return FindKey(curve, cache, frame, FloatFrames{});
    case ResAnimCurve::FrameType_Fixed:
        return curve.HasScaledFrames() ? FindKey(curve, cache, frame, ScaledFrames<u16>{curve}) : FindKey(curve, cache, frame, FixedFrames{});
    case ResAnimCurve::FrameType_Byte:
        return curve.HasScaledFrames() ? FindKey(curve, cache, frame, ScaledFrames<u8>{curve}) : FindKey(curve, cache, frame, ByteFrames{});
    }
}

f32 ReadStepValue(const ResAnimCurve& curve, s32 key) {
    switch (curve.GetKeyType()) {
    case ResAnimCurve::KeyType_Word: return static_cast<const f32*>(curve.pKeys)[key];
    case ResAnimCurve::KeyType_Half: return static_cast<const u16*>(curve.pKeys)[key] * curve.valueScale + curve.valueOffset;
    default: return static_cast<const u8*>(curve.pKeys)[key] * curve.valueScale + curve.valueOffset;
    }
}

f32 ReadValue(const ResAnimCurve& curve, s32 key) {
    switch (curve.GetCurveType()) {
    case ResAnimCurve::CurveType_StepInt: return ReadStepValue(curve, key);
    case ResAnimCurve::CurveType_StepBool: return static_cast<f32>(static_cast<const u8*>(curve.pKeys)[key / 8] >> (key & 7) & 1);
    default: return static_cast<const f32*>(curve.pKeys)[key];
    }
}

}  // namespace

f32 ResAnimCurve::WrapFrameCached(f32 frame, f32& valueOffsetOut) const {
    if (frame >= startFrame && frame <= endFrame) return frame;
    const bool isBefore = frame < startFrame;
    const WrapMode mode = isBefore ? GetPreWrap() : GetPostWrap();
    if (mode == WrapMode_Clamp) return isBefore ? startFrame : endFrame;

    // (turns and rest are counted from the start on both sides)
    const f32 outside = isBefore ? startFrame - frame : frame - startFrame;
    const f32 duration = endFrame - startFrame;
    const s32 turns = static_cast<s32>(outside / duration);
    const f32 rest = outside - duration * static_cast<f32>(turns);
    if (mode == WrapMode_Mirror) return (turns & 1) != 0 ? endFrame - rest : startFrame + rest;
    if (mode == WrapMode_RelativeRepeat) valueOffsetOut += cachedDelta * static_cast<f32>(isBefore ? ~turns : turns);
    return isBefore ? endFrame - rest : startFrame + rest;
}

s32 ResAnimCurve::EvalIntCached(CurveCache& cache, f32 frame) const {
    f32 moved = 0.0f;
    UpdateKey(*this, cache, WrapFrameCached(frame, moved));
    if (cache.valid == 0) {
        cache.value = ReadValue(*this, cache.key);
        cache.valid = 1;
    }
    return static_cast<s32>(cache.value + moved);
}

}  // namespace agl
