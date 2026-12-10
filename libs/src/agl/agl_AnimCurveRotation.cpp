#include <array>
#include <bit>

#include "agl/agl_TexResMgr.h"
#include "nn/util/util_Math.h"

namespace agl {

namespace {

using nn::util::Float4;

struct SquadKey {
    Float4 rotation;
    Float4 control;
};

f32 Dot(const Float4& a, const Float4& b) { return (a.x * b.x + a.z * b.z) + (a.y * b.y + a.w * b.w); }
Float4 Combine(const Float4& a, f32 weightA, const Float4& b, f32 weightB) {
    return {a.x * weightA + b.x * weightB, a.y * weightA + b.y * weightB, a.z * weightA + b.z * weightB, a.w * weightA + b.w * weightB};
}

Float4 Normalize(const Float4& q) {
    constexpr f32 Smallest = 1e-5f;
    const f32 square = Dot(q, q);
    if (square < Smallest) return {0.0f, 0.0f, 0.0f, 0.0f};
    const f32 factor = 1.0f / nn::util::math::sqrt(square);
    return {q.x * factor, q.y * factor, q.z * factor, q.w * factor};
}

Float4 Multiply(const Float4& a, const Float4& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
            a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

constexpr f32 Pi = 3.1415927f;
constexpr f32 AlmostEqual = 0.99999f;   // the cosine from which the arc is a straight line

struct Weights {
    f32 a;
    f32 b;
    bool isLine;
};

/// The parts of two rotations on the shorter arc between them; isReversed: on the half turn less
Weights GetArcWeights(const Float4& a, const Float4& b, f32 t, bool isReversed) {
    const f32 dot = Dot(a, b);
    const f32 sign = dot < 0.0f ? -1.0f : 1.0f;
    const f32 cosine = nn::util::math::fabs(dot);
    if (cosine > AlmostEqual) return {1.0f - t, t * sign, true};
    const f32 angle = nn::util::math::acos(cosine);
    const f32 sine = nn::util::math::sin(angle);
    if (isReversed) {
        const f32 moved = t * (angle - Pi);
        return {nn::util::math::sin(angle - moved) / sine, sign * (nn::util::math::sin(moved) / sine), false};
    }
    return {nn::util::math::sin((1.0f - t) * angle) / sine, sign * (nn::util::math::sin(t * angle) / sine), false};
}

Float4 Slerp(const Float4& a, const Float4& b, f32 t, bool isReversed) {
    const Weights weights = GetArcWeights(a, b, t, isReversed);
    const Float4 result = Combine(a, weights.a, b, weights.b);
    return weights.isLine ? Normalize(result) : result;
}

/// (no normalization)
Float4 SlerpInner(const Float4& a, const Float4& b, f32 t) {
    const Weights weights = GetArcWeights(a, b, t, false);
    return Combine(a, weights.a, b, weights.b);
}

f32 GetKeyTime(const CurveCache& cache, f32 frame) { return (frame - cache.start) / (cache.end - cache.start); }

Float4 EvalSlerp(const ResAnimCurve& curve, CurveCache& cache, f32 frame) {
    cache.valid = 0;
    const Float4* pKey = static_cast<const Float4*>(curve.pKeys) + cache.key;
    if (cache.key == curve.keyCount - 1) return pKey[0];
    return Slerp(pKey[0], pKey[1], GetKeyTime(cache, frame), false);
}

Float4 EvalNlerp(const ResAnimCurve& curve, CurveCache& cache, f32 frame) {
    cache.valid = 1;
    const Float4* pKey = static_cast<const Float4*>(curve.pKeys) + cache.key;
    if (cache.key == curve.keyCount - 1) return pKey[0];
    const f32 t = GetKeyTime(cache, frame);
    const f32 sign = Dot(pKey[0], pKey[1]) < 0.0f ? -1.0f : 1.0f;
    const auto mix = [&](f32 a, f32 b) { return a + (sign * b - a) * t; };
    return Normalize({mix(pKey[0].x, pKey[1].x), mix(pKey[0].y, pKey[1].y), mix(pKey[0].z, pKey[1].z), mix(pKey[0].w, pKey[1].w)});
}

/// (of the last key too: it reads the one behind it)
Float4 EvalSquad(const ResAnimCurve& curve, CurveCache& cache, f32 frame) {
    cache.valid = 1;
    const SquadKey* pKey = static_cast<const SquadKey*>(curve.pKeys) + cache.key;
    const f32 t = GetKeyTime(cache, frame);
    const Float4 rotation = SlerpInner(pKey[0].rotation, pKey[1].rotation, t);
    const Float4 control = SlerpInner(pKey[0].control, pKey[1].control, t);
    const bool isReversed = (Dot(pKey[0].control, pKey[0].rotation) < 0.0f) != (Dot(control, rotation) < 0.0f);
    return Slerp(rotation, control, (t + t) * (1.0f - t), isReversed);
}

}  // namespace

const Float4& ResAnimCurve::GetRotationDelta() const {
    return *std::bit_cast<const Float4*>(std::array<f32, 2>{valueOffset, cachedDelta});
}

Float4 ResAnimCurve::EvalRotation(CurveCache& cache, f32 frame) const {
    s32 repeats = 0;
    if (IsValueCached()) {
        frame = WrapFrameCached(frame, repeats);
        UpdateKeyCached(cache, frame);
    } else {
        frame = WrapFrame(frame, repeats);
        UpdateKey(cache, frame);
    }

    Float4 rotation{0.0f, 0.0f, 0.0f, 1.0f};
    switch (GetCurveType()) {
    case CurveType_Slerp: rotation = EvalSlerp(*this, cache, frame); break;
    case CurveType_Nlerp: rotation = EvalNlerp(*this, cache, frame); break;
    case CurveType_Squad: rotation = EvalSquad(*this, cache, frame); break;
    default: break;   // (not a rotation curve)
    }

    Float4 turned{0.0f, 0.0f, 0.0f, 1.0f};
    if (repeats != 0) {
        const Float4& delta = GetRotationDelta();
        const Float4 step = repeats < 0 ? Float4{-delta.x, -delta.y, -delta.z, delta.w} : delta;
        for (s32 i = 0; i < nn::util::math::abs(repeats); ++i) turned = Multiply(step, turned);
    }
    return Multiply(rotation, turned);
}

}  // namespace agl
