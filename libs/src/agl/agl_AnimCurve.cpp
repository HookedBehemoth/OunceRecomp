
#include "agl/agl_TexResMgr.h"
#include "nn/util/util_Math.h"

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

namespace {
namespace cached {

/// The units of the keys' frames: from and to frames of the curve
struct FloatFrames {
    using Key = f32;
    f32 FromFrame(f32 frame) const { return frame; }
    f32 ToFrame(f32 key) const { return key; }
};

struct FixedFrames {
    using Key = s16;
    static constexpr f32 Scale = 32.0f;
    s32 FromFrame(f32 frame) const { return static_cast<s32>(nn::util::math::floor(frame * Scale)); }
    f32 ToFrame(s16 key) const { return static_cast<f32>(key) / Scale; }
};

struct ByteFrames {
    using Key = u8;
    u32 FromFrame(f32 frame) const { return static_cast<u32>(static_cast<s32>(nn::util::math::floor(frame))); }   // (below 0: behind every key)
    f32 ToFrame(u8 key) const { return static_cast<f32>(key); }
};

/// Frames from the curve's start, in the curve's frame scale
template <typename T>
struct ScaledFrames {
    using Key = T;
    const ResAnimCurve& curve;
    u32 FromFrame(f32 frame) const {   // (below 0: behind every key)
        return static_cast<u32>(static_cast<s32>(nn::util::math::floor((frame - curve.startFrame) / curve.frameScale)));
    }
    f32 ToFrame(T key) const { return curve.startFrame + curve.frameScale * static_cast<f32>(key); }
};

f32 GetDistance(f32 first, f32 target) { return target - first; }
s32 GetDistance(s32 first, s32 target) { return target - first; }
s32 GetDistance(s32 first, u32 target) { return static_cast<s32>(target) - first; }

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
    s32 key = GuessKey(GetDistance(pFrames[0], target), pFrames[last] - pFrames[0], curve.keyCount);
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
    if (curve.GetCurveType() == ResAnimCurve::CurveType_BakedFloat) {   // (a key a frame)
        const s32 key = static_cast<s32>(frame - curve.startFrame);
        const f32 start = curve.startFrame + static_cast<f32>(key);
        cache.valid = 0;
        return SetKey(cache, key, start, start + 1.0f);
    }
    switch (curve.GetFrameType()) {
    case ResAnimCurve::FrameType_Float:
        return FindKey(curve, cache, frame, FloatFrames{});
    case ResAnimCurve::FrameType_Fixed:
        return curve.HasScaledFrames() ? FindKey(curve, cache, frame, ScaledFrames<u16>{curve}) : FindKey(curve, cache, frame, FixedFrames{});
    case ResAnimCurve::FrameType_Byte:
        return curve.HasScaledFrames() ? FindKey(curve, cache, frame, ScaledFrames<u8>{curve}) : FindKey(curve, cache, frame, ByteFrames{});
    }
}

f32 ReadStepValue(const ResAnimCurve& curve, s32 key, ResAnimCurve::KeyType keyType) {
    switch (keyType) {
    case ResAnimCurve::KeyType_Word: return static_cast<const f32*>(curve.pKeys)[key];
    case ResAnimCurve::KeyType_Half: return static_cast<const u16*>(curve.pKeys)[key] * curve.valueScale + curve.valueOffset;
    default: return static_cast<const u8*>(curve.pKeys)[key] * curve.valueScale + curve.valueOffset;
    }
}

/// A cubic curve's key: its value and its slope
struct CubicKey {
    f32 value;
    f32 slope;
};

/// Half and byte keys stand behind the slopes' own scale and offset
template <typename Value>
CubicKey ReadCubicKey(const ResAnimCurve& curve, s32 key) {
    struct SlopeRange {
        f32 scale;
        f32 offset;
    };
    const auto* pRange = static_cast<const SlopeRange*>(curve.pKeys);
    const Value* pKey = reinterpret_cast<const Value*>(pRange + 1) + 2 * key;
    return {static_cast<f32>(pKey[0]) * curve.valueScale + curve.valueOffset, static_cast<f32>(pKey[1]) * pRange->scale + pRange->offset};
}

CubicKey ReadCubicKey(const ResAnimCurve& curve, s32 key) {
    switch (curve.GetKeyType()) {
    case ResAnimCurve::KeyType_Word: return static_cast<const CubicKey*>(curve.pKeys)[key];
    case ResAnimCurve::KeyType_Half: return ReadCubicKey<u16>(curve, key);
    default: return ReadCubicKey<u8>(curve, key);
    }
}

f32 EvalCubic(const ResAnimCurve& curve, CurveCache& cache, f32 frame) {
    const f32 length = cache.end - cache.start;
    if (cache.valid == 0) {
        const CubicKey key = ReadCubicKey(curve, cache.key);
        if (cache.key == curve.keyCount - 1) return key.value;
        const CubicKey next = ReadCubicKey(curve, cache.key + 1);
        const f32 difference = next.value - key.value;
        cache.value = key.value;
        cache.change[0] = length * key.slope;
        cache.change[1] = difference * 3.0f - length * (key.slope * 2.0f + next.slope);
        cache.change[2] = length * (key.slope + next.slope) - difference * 2.0f;
        cache.valid = 1;
    }
    const f32 t = (frame - cache.start) / length;
    return (cache.change[2] * t + cache.change[1]) * t * t + (cache.change[0] * t + cache.value);
}

f32 EvalLinear(const ResAnimCurve& curve, CurveCache& cache, f32 frame, ResAnimCurve::KeyType keyType) {
    if (cache.valid == 0) {
        const f32 value = ReadStepValue(curve, cache.key, keyType);
        if (cache.key == curve.keyCount - 1) return value;
        cache.value = value;
        cache.change[0] = ReadStepValue(curve, cache.key + 1, keyType) - value;
        cache.valid = 1;
    }
    return cache.value + cache.change[0] * (frame - cache.start) / (cache.end - cache.start);
}

f32 EvalStep(const ResAnimCurve& curve, CurveCache& cache) {
    if (cache.valid == 0) {
        cache.value = ReadStepValue(curve, cache.key, curve.GetKeyType());
        cache.valid = 1;
    }
    return cache.value;
}

f32 ReadValue(const ResAnimCurve& curve, s32 key) {
    switch (curve.GetCurveType()) {
    case ResAnimCurve::CurveType_StepInt: return ReadStepValue(curve, key, curve.GetKeyType());
    case ResAnimCurve::CurveType_StepBool: return static_cast<f32>(static_cast<const u8*>(curve.pKeys)[key / 8] >> (key & 7) & 1);
    default: return static_cast<const f32*>(curve.pKeys)[key];
    }
}

}  // namespace cached
}  // namespace

void ResAnimCurve::UpdateKeyCached(CurveCache& cache, f32 frame) const { cached::UpdateKey(*this, cache, frame); }

f32 ResAnimCurve::WrapFrameCached(f32 frame, f32& offset) const {
    s32 repeats;
    frame = WrapFrameCached(frame, repeats);
    if (repeats != 0) offset += cachedDelta * static_cast<f32>(repeats);
    return frame;
}

f32 ResAnimCurve::WrapFrameCached(f32 frame, s32& repeats) const {
    repeats = 0;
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
    if (mode == WrapMode_RelativeRepeat) repeats = isBefore ? ~turns : turns;
    return isBefore ? endFrame - rest : startFrame + rest;
}

s32 ResAnimCurve::EvalIntCached(CurveCache& cache, f32 frame) const {
    f32 moved = 0.0f;
    UpdateKeyCached(cache, WrapFrameCached(frame, moved));
    if (cache.valid == 0) {
        cache.value = cached::ReadValue(*this, cache.key);
        cache.valid = 1;
    }
    return static_cast<s32>(cache.value + moved);
}

f32 ResAnimCurve::EvalFloatCached(CurveCache& cache, f32 frame) const {
    f32 moved = 0.0f;
    frame = WrapFrameCached(frame, moved);
    UpdateKeyCached(cache, frame);
    switch (GetCurveType()) {
    case CurveType_Cubic: return cached::EvalCubic(*this, cache, frame) + moved;
    case CurveType_Linear: return cached::EvalLinear(*this, cache, frame, GetKeyType()) + moved;
    case CurveType_BakedFloat: return cached::EvalLinear(*this, cache, frame, KeyType_Word) + moved;   // (whatever its key type)
    case CurveType_StepFloat: return cached::EvalStep(*this, cache) + moved;
    default: return moved;   // (the other types: not evaluated as floats; the engine stops)
    }
}

}  // namespace agl
