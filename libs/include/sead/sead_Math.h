#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace sead {

/// An angle index's sample of sead's sine table: 256 a turn, each with the step to the next for the index's lower 24
/// bits
struct SinCosSample {
    f32 sin;
    f32 sinStep;
    f32 cos;
    f32 cosStep;
};
static_assert(sizeof(SinCosSample) == 0x10);
/// sead::Mathf's table, the game's
__attribute__((weak)) extern const SinCosSample cSinCosTable[];

/// The rotation by the angle indices (2^32 a turn) about x, then y, then z, from the table; no translation (sead's
/// Matrix34 makeRIdx)
GUEST_REPLACE(sead_mtx34_make_r_idx) void MakeRotationIdx(nn::util::MatrixRowMajor4x3f* pOut, u32 x, u32 y, u32 z);

inline nn::util::MatrixRowMajor4x3f MakeRotationIdx(u32 x, u32 y, u32 z) {
    nn::util::MatrixRowMajor4x3f out;
    MakeRotationIdx(&out, x, y, z);
    return out;
}

}  // namespace sead
