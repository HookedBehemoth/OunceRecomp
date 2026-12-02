#include "agl/agl_TexResMgr.h"

namespace agl {

namespace {

/// A frame in the unit of the keys' frames
template <typename Frame>
struct FrameUnit;

template <>
struct FrameUnit<f32> {
    static f32 FromFrame(f32 frame) { return frame; }
    static f32 ToFrame(f32 key) { return key; }
};

template <>
struct FrameUnit<s16> {
    static constexpr f32 Scale = 32.0f;
    static s32 FromFrame(f32 frame) {
        const f32 scaled = frame * Scale;
        const s32 whole = static_cast<s32>(scaled);
        return static_cast<f32>(whole) > scaled ? whole - 1 : whole;
    }
    static f32 ToFrame(s16 key) { return static_cast<f32>(key) / Scale; }
};

template <>
struct FrameUnit<u8> {
    static u32 FromFrame(f32 frame) { return static_cast<u32>(static_cast<s32>(frame)); }   // (below 0: behind every key)
    static f32 ToFrame(u8 key) { return static_cast<f32>(key); }
};

/// The key a frame follows, into the cache
template <typename Frame>
void FindKey(const ResAnimCurve& curve, CurveCache& cache, f32 frame) {
    using Unit = FrameUnit<Frame>;
    const Frame* pFrames = static_cast<const Frame*>(curve.pFrames);
    const s32 last = curve.keyCount - 1;
    const auto target = Unit::FromFrame(frame);
    if (pFrames[last] <= target) {
        cache.key = last;
        cache.start = Unit::ToFrame(pFrames[last]);
        cache.end = cache.start + 1.0f;
        return;
    }

    // the neighbour of the key found before
    if (cache.start != CurveCache::NoFrame) {
        const s32 key = cache.key;
        if (pFrames[key] < target) {
            if (key < last && target < pFrames[key + 2]) {
                cache.key = key + 1;
                cache.start = cache.end;
                cache.end = Unit::ToFrame(pFrames[key + 2]);
                return;
            }
        } else if (key > 0 && pFrames[key - 1] <= target) {
            cache.key = key - 1;
            cache.end = cache.start;
            cache.start = Unit::ToFrame(pFrames[key - 1]);
            return;
        }
    }

    // from where it would be among evenly spaced keys
    const s32 guess = static_cast<s32>((frame - curve.startFrame) * static_cast<f32>(curve.keyCount) /
                                       (curve.endFrame - curve.startFrame));
    s32 key = guess < last ? guess : last;
    if (target < pFrames[key]) {
        do --key;
        while (target < pFrames[key]);
    } else {
        while (pFrames[key + 1] <= target) ++key;
    }
    cache.key = key;
    cache.start = Unit::ToFrame(pFrames[key]);
    cache.end = Unit::ToFrame(pFrames[key + 1]);
}

void UpdateKey(const ResAnimCurve& curve, CurveCache& cache, f32 frame) {
    if (cache.start <= frame && frame < cache.end) return;
    switch (curve.GetFrameType()) {
    case ResAnimCurve::FrameType_Float: FindKey<f32>(curve, cache, frame); break;
    case ResAnimCurve::FrameType_Fixed: FindKey<s16>(curve, cache, frame); break;
    case ResAnimCurve::FrameType_Byte: FindKey<u8>(curve, cache, frame); break;
    }
}

s32 ReadKey(const ResAnimCurve& curve, s32 key) {
    switch (curve.GetKeyType()) {
    case ResAnimCurve::KeyType_Word: return static_cast<const s32*>(curve.pKeys)[key];
    case ResAnimCurve::KeyType_Half: return static_cast<const s16*>(curve.pKeys)[key];
    default: return static_cast<const s8*>(curve.pKeys)[key];
    }
}

s32 ReadBool(const ResAnimCurve& curve, s32 key) {
    constexpr s32 WordShift = 5;
    constexpr s32 BitMask = 31;
    const u32 word = static_cast<const u32*>(curve.pKeys)[key >> WordShift];
    return static_cast<s32>(word >> (key & BitMask) & 1u);
}

// A float curve's keys as they are stored, at a frame

template <typename Value>
f32 ReadCubic(const ResAnimCurve& curve, const CurveCache& cache, f32 frame) {
    const Value* pFactors = static_cast<const Value*>(curve.pKeys) + 4 * cache.key;   // of 1, t, t^2, t^3
    const f32 t = (frame - cache.start) / (cache.end - cache.start);
    const f32 c0 = pFactors[0], c1 = pFactors[1], c2 = pFactors[2], c3 = pFactors[3];
    return (c3 * t + c2) * t * t + (c1 * t + c0);
}

template <typename Value>
f32 ReadLinear(const ResAnimCurve& curve, const CurveCache& cache, f32 frame) {
    const Value* pKey = static_cast<const Value*>(curve.pKeys) + 2 * cache.key;   // the value, the change to the next
    const f32 t = (frame - cache.start) / (cache.end - cache.start);
    return static_cast<f32>(pKey[1]) * t + static_cast<f32>(pKey[0]);
}

template <typename Value>
f32 ReadBaked(const ResAnimCurve& curve, f32 frame) {
    const Value* pKey = static_cast<const Value*>(curve.pKeys) + (static_cast<s32>(frame) - static_cast<s32>(curve.startFrame));
    const f32 t = frame - static_cast<f32>(static_cast<s32>(frame));
    return (1.0f - t) * static_cast<f32>(pKey[0]) + static_cast<f32>(pKey[1]) * t;
}

template <typename Value>
f32 ReadFloat(const ResAnimCurve& curve, CurveCache& cache, f32 frame) {
    switch (curve.GetCurveType()) {
    case ResAnimCurve::CurveType_Cubic:
        UpdateKey(curve, cache, frame);
        return ReadCubic<Value>(curve, cache, frame);
    case ResAnimCurve::CurveType_Linear:
        UpdateKey(curve, cache, frame);
        return ReadLinear<Value>(curve, cache, frame);
    case ResAnimCurve::CurveType_BakedFloat:
        return ReadBaked<Value>(curve, frame);
    default:
        return 0.0f;   // (the other types: not evaluated as floats)
    }
}

}  // namespace

void ResAnimCurve::UpdateKey(CurveCache& cache, f32 frame) const { agl::UpdateKey(*this, cache, frame); }

f32 ResAnimCurve::WrapFrame(f32 frame, s32& repeats) const {
    repeats = 0;
    if (frame >= startFrame && frame <= endFrame) return frame;
    const f32 before = startFrame - frame;
    const bool isBefore = before > 0.0f;
    const WrapMode mode = isBefore ? GetPreWrap() : GetPostWrap();
    if (mode == WrapMode_Clamp) return isBefore ? startFrame : endFrame;

    const f32 outside = isBefore ? before : frame - endFrame;
    const f32 duration = endFrame - startFrame;
    const s32 turns = static_cast<s32>(outside / duration);
    const f32 rest = outside - duration * static_cast<f32>(turns);
    bool fromStart = !isBefore;
    if (mode == WrapMode_Mirror) fromStart = ((turns & 1) != 0) == !isBefore;
    if (mode == WrapMode_RelativeRepeat) repeats = isBefore ? -(turns + 1) : turns + 1;
    return fromStart ? startFrame + rest : endFrame - rest;
}

s32 ResAnimCurve::EvalInt(CurveCache& cache, f32 frame) const {
    if (IsValueCached()) return EvalIntCached(cache, frame);
    s32 repeats;
    frame = WrapFrame(frame, repeats);
    const s32 offset = this->offset + delta * repeats;
    switch (GetCurveType()) {
    case CurveType_StepInt:
        UpdateKey(cache, frame);
        return ReadKey(*this, cache.key) + offset;
    case CurveType_BakedInt:
        return ReadKey(*this, static_cast<s32>(frame) - static_cast<s32>(startFrame)) + offset;
    case CurveType_StepBool:
        UpdateKey(cache, frame);
        return ReadBool(*this, cache.key) + offset;
    case CurveType_BakedBool:
        return ReadBool(*this, static_cast<s32>(frame) - static_cast<s32>(startFrame)) + offset;
    default:
        return offset;   // (the float curve types: not evaluated as integers)
    }
}

f32 ResAnimCurve::EvalFloat(CurveCache& cache, f32 frame) const {
    if (IsValueCached()) return EvalFloatCached(cache, frame);
    s32 repeats;
    frame = WrapFrame(frame, repeats);
    f32 value;
    switch (GetKeyType()) {
    case KeyType_Word: value = ReadFloat<f32>(*this, cache, frame); break;
    case KeyType_Half: value = ReadFloat<s16>(*this, cache, frame); break;
    default: value = ReadFloat<s8>(*this, cache, frame); break;
    }
    return value * resultScale + (resultOffset + resultDelta * static_cast<f32>(repeats));
}

}  // namespace agl
