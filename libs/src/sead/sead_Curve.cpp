#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "sead/sead_Curve.h"

namespace sead {

namespace {

constexpr f32 kTwoPi = 6.2831855f;

/// The weights of a cubic part's ends and slopes
f32 CalcHermite(f32 from, f32 fromSlope, f32 to, f32 toSlope, f32 t) {
    const f32 t2 = t * t;
    const f32 t3 = t2 * t;
    const f32 toWeight = nn::util::math::fma(t3, -2.0f, t2 * 3.0f);
    const f32 fromWeight = nn::util::math::fma(t2 + t2, t, 1.0f - t2 * 3.0f);
    const f32 ends = nn::util::math::fma(to, toWeight, from * fromWeight);
    return nn::util::math::fma(toSlope, t3 - t2, nn::util::math::fma(fromSlope, (t - (t2 + t2)) + t3, ends));
}

f32 CalcLinear(const f32* pData, s32 count, f32 t) {
    if (t < 0.0f) return pData[0];
    const s32 last = count - 1;
    const f32 position = t * static_cast<f32>(last);
    const s32 index = static_cast<s32>(position);
    if (index >= last) return pData[last];
    return nn::util::math::fma(position - static_cast<f32>(index), pData[index + 1] - pData[index], pData[index]);
}

f32 CalcHermiteSteps(const f32* pData, s32 count, f32 t) {
    if ((count & 1) != 0) return 0.0f;
    if (t < 0.0f) return pData[0];
    const s32 last = count / 2 - 1;
    const f32 position = t * static_cast<f32>(last);
    const s32 index = static_cast<s32>(position);
    if (index >= last) return pData[last * 2];
    const f32* pKey = &pData[index * 2];
    return CalcHermite(pKey[0], pKey[1], pKey[2], pKey[3], position - static_cast<f32>(index));
}

f32 CalcStep(const f32* pData, s32 count, f32 t) {
    return pData[static_cast<s32>(nn::util::Clamp(t, 0.0f, 1.0f) * static_cast<f32>(count - 1))];
}

/// The key before the parameter, of keys of keySize numbers; null: outside, and the value there is in *pValue
const f32* FindKey(const f32* pData, s32 count, s32 keySize, f32 t, f32* pValue) {
    const s32 keyCount = count / keySize;
    const f32* pLast = pData + (keyCount - 1) * keySize;
    *pValue = t <= pData[0] ? pData[1] : pLast[1];
    if (t <= pData[0] || !(t < pLast[0])) return nullptr;
    const f32* pKey = pData;
    while (!(t < pKey[keySize])) pKey += keySize;
    return pKey;
}

f32 CalcLinearKeys(const f32* pData, s32 count, f32 t) {
    f32 value;
    const f32* pKey = FindKey(pData, count, 2, t, &value);
    if (pKey == nullptr) return value;
    return nn::util::math::fma(pKey[3] - pKey[1], (t - pKey[0]) / (pKey[2] - pKey[0]), pKey[1]);
}

f32 CalcStepKeys(const f32* pData, s32 count, f32 t) {
    f32 value;
    const f32* pKey = FindKey(pData, count, 2, t, &value);
    return pKey == nullptr ? value : pKey[1];
}

f32 CalcHermiteKeys(const f32* pData, s32 count, f32 t, bool hasParameterSlopes) {
    constexpr s32 kKeySize = 3;
    f32 value;
    const f32* pKey = FindKey(pData, count, kKeySize, t, &value);
    if (pKey == nullptr) return value;
    const f32 length = pKey[3] - pKey[0];
    const f32 slopeScale = hasParameterSlopes ? length : 1.0f;
    return CalcHermite(pKey[1], pKey[2] * slopeScale, pKey[4], pKey[5] * slopeScale, (t - pKey[0]) / length);
}

}  // namespace

f32 Curve::Calc(f32 t) const {
    switch (info.type) {
    case CurveType_Linear: return CalcLinear(pData, info.count, t);
    case CurveType_Hermite: return CalcHermiteSteps(pData, info.count, t);
    case CurveType_Step: return CalcStep(pData, info.count, t);
    case CurveType_Sin: return pData[1] * nn::util::math::sin(t * pData[0] * kTwoPi);
    case CurveType_Cos: return pData[1] * nn::util::math::cos(t * pData[0] * kTwoPi);
    case CurveType_SinSquared: {
        const f32 sine = nn::util::math::sin(t * pData[0] * kTwoPi);
        return sine * sine * pData[1];
    }
    case CurveType_LinearKeys: return CalcLinearKeys(pData, info.count, t);
    case CurveType_HermiteKeys: return CalcHermiteKeys(pData, info.count, t, false);
    case CurveType_StepKeys: return CalcStepKeys(pData, info.count, t);
    case CurveType_HermiteKeysB: return CalcHermiteKeys(pData, info.count, t, true);
    default: return 0.0f;
    }
}

}  // namespace sead
