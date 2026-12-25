#pragma once

#include "nn/types.h"

// Curves of numbers (sead::hostio's): a value over a parameter, 0 to 1 for the kinds at even steps

namespace sead {

enum CurveType : u8 {
    CurveType_Linear = 0,         // values at even steps
    CurveType_Hermite = 1,        // value, slope at even steps
    CurveType_Step = 2,           // values at even steps
    CurveType_Sin = 3,            // frequency, amplitude
    CurveType_Cos = 4,
    CurveType_SinSquared = 5,
    CurveType_LinearKeys = 6,     // parameter, value
    CurveType_HermiteKeys = 7,    // parameter, value, slope over the part between two keys
    CurveType_StepKeys = 8,       // parameter, value
    CurveType_Spline = 9,         // 0 always
    CurveType_HermiteKeysB = 10,  // parameter, value, slope over the parameter
};

/// What a curve is
struct CurveInfo {
    u8 type = 0;       // CurveType_*
    u8 reserved1 = 0;
    u8 reserved2 = 0;
    u8 count = 0;      // numbers in the data
};

struct Curve {
    f32 Calc(f32 t) const;

    u64 reserved00 = 0;
    const f32* pData = nullptr;   // +0x08
    CurveInfo info;               // +0x10
    u32 reserved14 = 0;
};
static_assert(sizeof(Curve) == 0x18);
static_assert(NN_OFFSETOF(Curve, pData) == 0x08);
static_assert(NN_OFFSETOF(Curve, info) == 0x10);

}  // namespace sead
