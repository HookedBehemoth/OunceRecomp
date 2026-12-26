#include <numbers>

#include "gsys/gsys_EnvPalette.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace {

using nn::util::math::fma;

enum CurveType : u32 {
    CurveType_Linear = 0,        // values at even steps
    CurveType_Hermite = 1,       // value, slope at even steps
    CurveType_Step = 2,          // values at even steps
    CurveType_Sin = 3,           // frequency, amplitude
    CurveType_Cos = 4,
    CurveType_SinSquared = 5,
    CurveType_LinearKeys = 6,    // time, value
    CurveType_UnitKeys = 7,      // time, value, slope (of the part between two keys)
    CurveType_StepKeys = 8,      // time, value
    CurveType_HermiteKeys = 10,  // time, value, slope
    CurveType_SplitKeys = 11,    // time, value, slope before, slope after
};

/// length: of the part, in the slopes' unit
f32 CalcHermite(f32 from, f32 fromSlope, f32 to, f32 toSlope, f32 t, f32 length) {
    const f32 t2 = t * t;
    const f32 twice = t * (t + t);
    const f32 thrice = t * (t * 3.0f);
    const f32 fromWeight = fma(twice, t, -thrice) + 1.0f;
    const f32 toWeight = fma(t * (t * -2.0f), t, thrice);
    const f32 fromSlopeWeight = length * (t + fma(t2, t, -twice));
    const f32 toSlopeWeight = length * fma(t2, t, -t2);
    return fma(toSlope, toSlopeWeight, fma(fromSlope, fromSlopeWeight, fma(from, fromWeight, to * toWeight)));
}

/// t: 0 to 1 over the values
f32 CalcLinear(const f32* pValues, s32 valueCount, f32 t) {
    const f32 position = t * static_cast<f32>(valueCount - 1);
    s32 index = static_cast<s32>(position);
    if (index >= valueCount - 1) index = valueCount - 2;
    index = nn::util::Max(index, 0);
    const f32 from = pValues[index];
    return fma(pValues[index + 1] - from, position - static_cast<f32>(index), from);
}

f32 CalcHermiteSteps(const f32* pValues, s32 valueCount, f32 t) {
    if (valueCount & 1) return 0.0f;
    const s32 last = valueCount / 2 - 1;
    const f32 position = t * static_cast<f32>(last);
    if (!(t >= 0.0f)) return fma(pValues[1], position, pValues[0]);
    const s32 index = static_cast<s32>(position);
    if (index >= last) return fma(pValues[2 * last + 1], position - static_cast<f32>(last), pValues[2 * last]);
    const f32* pFrom = &pValues[2 * index];
    return CalcHermite(pFrom[0], pFrom[1], pFrom[2], pFrom[3], position - static_cast<f32>(index), 1.0f);
}

f32 CalcLinearKeys(const f32* pValues, s32 valueCount, f32 x) {
    const s32 keyCount = valueCount / 2;
    s32 index = 0;
    if (x > pValues[0]) {
        if (pValues[2 * keyCount - 2] <= x) {
            index = keyCount - 2;
        } else {
            while (index < keyCount && x >= pValues[2 * index + 2]) index++;
            if (index == keyCount) index = keyCount - 1;
        }
    }
    const f32* pKey = &pValues[2 * index];
    return fma(pKey[3] - pKey[1], (x - pKey[0]) / (pKey[2] - pKey[0]), pKey[1]);
}

f32 CalcStepKeys(const f32* pValues, s32 valueCount, f32 x) {
    const s32 keyCount = valueCount / 2;
    if (x <= pValues[0]) return pValues[1];
    if (pValues[2 * keyCount - 2] <= x) return pValues[2 * keyCount - 1];
    for (s32 i = 0; i < keyCount; i++) {
        if (x < pValues[2 * i + 2]) return pValues[2 * i + 1];
    }
    return 0.0f;
}

/// hasTimeScale: the slopes are per unit of x, else of the part
f32 CalcHermiteKeys(const f32* pValues, s32 valueCount, f32 x, bool hasTimeScale) {
    const s32 keyCount = valueCount / 3;
    if (x <= pValues[0]) return hasTimeScale ? fma(-(pValues[0] - x), pValues[2], pValues[1]) : pValues[1];
    const f32* pLast = &pValues[3 * (keyCount - 1)];
    if (pLast[0] <= x) return hasTimeScale ? fma(-(pLast[0] - x), pLast[2], pLast[1]) : pLast[1];
    for (const f32* pKey = pValues; pKey < pLast; pKey += 3) {
        if (x < pKey[3]) {
            const f32 length = pKey[3] - pKey[0];
            return CalcHermite(pKey[1], pKey[2], pKey[4], pKey[5], (x - pKey[0]) / length, hasTimeScale ? length : 1.0f);
        }
    }
    return 0.0f;
}

f32 CalcSplitKeys(const f32* pValues, s32 valueCount, f32 x) {
    const s32 keyCount = valueCount / 4;
    if (x <= pValues[0]) return fma(-(pValues[0] - x), pValues[2], pValues[1]);
    const f32* pLast = &pValues[4 * (keyCount - 1)];
    if (pLast[0] <= x) return fma(-(pLast[0] - x), pLast[3], pLast[1]);
    for (const f32* pKey = pValues; pKey < pLast; pKey += 4) {
        if (x < pKey[4]) {
            const f32 length = pKey[4] - pKey[0];
            return CalcHermite(pKey[1], pKey[3], pKey[5], pKey[6], (x - pKey[0]) / length, length);
        }
    }
    return 0.0f;
}

}  // namespace

f32 CalcParameterCurve(const agl::utl::ParameterCurve& curve, f32 x) {
    const f32* pValues = curve.pValues;
    const s32 valueCount = curve.valueCount;
    constexpr f32 TwoPi = 2.0f * std::numbers::pi_v<f32>;
    const auto clampToKeys = [&](s32 keySize) {
        return nn::util::Clamp(x, pValues[0], nn::util::Max(pValues[0], pValues[valueCount - keySize]));
    };
    switch (curve.type) {
    case CurveType_Linear:
        return CalcLinear(pValues, valueCount, nn::util::Clamp(x, 0.0f, curve.range) / curve.range);
    case CurveType_Hermite:
        return CalcHermiteSteps(pValues, valueCount, nn::util::Clamp(x, 0.0f, curve.range) / curve.range);
    case CurveType_Step: {
        const f32 t = nn::util::Clamp(nn::util::Clamp(x, 0.0f, curve.range) / curve.range, 0.0f, 1.0f);
        return pValues[static_cast<s32>(t * static_cast<f32>(valueCount - 1))];
    }
    case CurveType_Sin:
        return nn::util::math::sin(x * pValues[0] * TwoPi) * pValues[1];
    case CurveType_Cos:
        return nn::util::math::cos(x * pValues[0] * TwoPi) * pValues[1];
    case CurveType_SinSquared: {
        const f32 sin = nn::util::math::sin(x * pValues[0] * TwoPi);
        return sin * sin * pValues[1];
    }
    case CurveType_LinearKeys:
        return CalcLinearKeys(pValues, valueCount, clampToKeys(2));
    case CurveType_UnitKeys:
        return CalcHermiteKeys(pValues, valueCount, clampToKeys(3), false);
    case CurveType_StepKeys:
        return CalcStepKeys(pValues, valueCount, x);
    case CurveType_HermiteKeys:
        return CalcHermiteKeys(pValues, valueCount, clampToKeys(3), true);
    case CurveType_SplitKeys:
        return CalcSplitKeys(pValues, valueCount, clampToKeys(4));
    default:
        return 0.0f;
    }
}

}  // namespace gsys
