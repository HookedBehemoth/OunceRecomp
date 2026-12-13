#include "game/game_ActorTransformBlock.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"

#include <cstring>

namespace game {

namespace {

using nn::util::Float3;
using nn::util::MatrixRowMajor4x3f;
using nn::util::math::fma;

/// The sines and cosines of the Euler angles, x, y, z
struct EulerSinCos {
    Float3 s, c;
    explicit EulerSinCos(const Float3& angles) {
        nn::util::SinCos(&s.x, &c.x, angles.x);
        nn::util::SinCos(&s.y, &c.y, angles.y);
        nn::util::SinCos(&s.z, &c.z, angles.z);
    }
};

/// The matrix times the transform, then the copy's value and the mode's row into the block's current copy, flushed
void WriteTransform(ActorTransformBlock& owner, const MatrixRowMajor4x3f& matrix, const MatrixRowMajor4x3f& transform) {
    // each row: (0, 0, 0, w) plus the transform's rows by its x, y and z, each lane fused in turn
    MatrixRowMajor4x3f out;
    for (s32 row = 0; row < 3; ++row) {
        const f32* pRow = matrix.m[row];
        for (s32 lane = 0; lane < 4; ++lane) {
            f32 v = lane == 3 ? pRow[3] : 0.0f;
            for (s32 k = 0; k < 3; ++k) v = fma(transform.m[k][lane], pRow[k], v);
            out.m[row][lane] = v;
        }
    }

    const agl::UniformBlock& block = owner.block;
    const f32 value = static_cast<f32>(owner.copyValues[block.GetCurrentCopy()]) * (1.0f / 255.0f);
    const bool isZero = owner.mode == 0;
    const nn::util::Float4 tail[2] = {{value, 0.0f, 0.0f, 0.0f},
                                      {isZero ? 0.0f : 1.0f, isZero ? 1.0f : 0.0f, isZero ? 1.0f : 0.0f, isZero ? 0.25f : 1.0f}};
    // (the element 0 of the current copy: the game asks the alignment for it)
    (void)block.GetAlignedSize();
    u8* pDst = block.GetMemberAddress(0);
    std::memcpy(pDst, &out, sizeof(out));
    std::memcpy(pDst + sizeof(out), tail, sizeof(tail));
    block.FlushCurrentCopy();
}

}  // namespace

void WriteActorTransformBlock(ActorTransformBlock& owner, const MatrixRowMajor4x3f& matrix, const Float3& translation,
                              const Float3& angles, f32 height, f32 radius) {
    const f32 width = radius + radius;
    const EulerSinCos e(angles);
    const Float3& s = e.s;
    const Float3& c = e.c;

    // (the products as the game fuses them: fnmsub is fma(n, m, -a))
    const f32 s1s0 = s.y * s.x;
    const f32 s2c0 = s.z * c.x;
    const f32 c2c0 = c.z * c.x;
    const f32 c1w = c.y * width;
    const f32 s0h = s.x * height;
    const f32 a = fma(s1s0, c.z, -s2c0);
    const f32 b = fma(s1s0, s.z, c2c0);
    const f32 d = fma(s.z, s.x, s.y * c2c0);
    const f32 f = fma(s2c0, s.y, -(s.x * c.z));
    const MatrixRowMajor4x3f transform = {{
        {c1w * c.z, a * height, d * width, translation.x},
        {c1w * s.z, b * height, f * width, translation.y},
        {radius * -2.0f * s.y, s0h * c.y, c1w * c.x, translation.z},
    }};
    WriteTransform(owner, matrix, transform);
}

void WriteActorTransformBlockScaled(ActorTransformBlock& owner, const MatrixRowMajor4x3f& matrix, const Float3& translation,
                                    const Float3& angles, const Float3& scale) {
    const f32 sy2 = scale.y + scale.y;
    const f32 sz2 = scale.z + scale.z;
    const EulerSinCos e(angles);
    const Float3& s = e.s;
    const Float3& c = e.c;

    const f32 s1s0 = s.y * s.x;
    const f32 s2c0 = s.z * c.x;
    const f32 c2c0 = c.z * c.x;
    const f32 c1x = scale.x * (c.y + c.y);
    const f32 a = fma(s1s0, c.z, -s2c0);
    const f32 b = fma(s1s0, s.z, c2c0);
    const f32 d = fma(s.z, s.x, s.y * c2c0);
    const f32 f = fma(s2c0, s.y, -(s.x * c.z));
    const MatrixRowMajor4x3f transform = {{
        {c1x * c.z, a * sy2, d * sz2, translation.x},
        {c1x * s.z, b * sy2, f * sz2, translation.y},
        {scale.x * -2.0f * s.y, s.x * c.y * sy2, c.x * c.y * sz2, translation.z},
    }};
    WriteTransform(owner, matrix, transform);
}

}  // namespace game
