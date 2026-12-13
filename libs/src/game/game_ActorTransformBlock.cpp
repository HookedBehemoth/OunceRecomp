#include "game/game_ActorTransformBlock.h"

#include "nn/util/util_Arithmetic.h"
#include "nn/util/util_Math.h"

#include <cstring>

namespace game {

namespace {

using nn::util::math::fma;

/// The rows times the columns, then the copy's value and the mode's row into the block's current copy, flushed
void WriteTransformColumns(ActorTransformBlock& owner, const f32 (*pRows)[4], const f32 (&columns)[3][4]) {
    // each row: (0, 0, 0, w) plus the columns by its x, y and z, each lane fused in turn
    f32 out[3][4];
    for (s32 row = 0; row < 3; ++row) {
        const f32* pRow = pRows[row];
        for (s32 lane = 0; lane < 4; ++lane) {
            f32 v = lane == 3 ? pRow[3] : 0.0f;
            for (s32 k = 0; k < 3; ++k) v = fma(columns[k][lane], pRow[k], v);
            out[row][lane] = v;
        }
    }

    const agl::UniformBlock& block = owner.GetBlock();
    const f32 value = static_cast<f32>(owner.copyValues[block.GetCurrentCopy()]) * (1.0f / 255.0f);
    const bool isZero = owner.mode == 0;
    const f32 tail[8] = {value, 0.0f, 0.0f, 0.0f, isZero ? 0.0f : 1.0f, isZero ? 1.0f : 0.0f, isZero ? 1.0f : 0.0f,
                         isZero ? 0.25f : 1.0f};
    // (the element 0 of the current copy: the game asks the alignment for it)
    (void)block.GetAlignedSize();
    u8* pDst = block.GetMemberAddress(0);
    std::memcpy(pDst, out, sizeof(out));
    std::memcpy(pDst + sizeof(out), tail, sizeof(tail));
    block.FlushCurrentCopy();
}

}  // namespace

void WriteActorTransformBlock(ActorTransformBlock& owner, const f32 (*pRows)[4], const f32* pTranslation, const f32* pAngles,
                              f32 height, f32 radius) {
    const f32 width = radius + radius;
    f32 s[3], c[3];
    for (s32 k = 0; k < 3; ++k) nn::util::SinCos(&s[k], &c[k], pAngles[k]);

    // (the columns as the game fuses them: fnmsub is fma(n, m, -a))
    const f32 s1s0 = s[1] * s[0];
    const f32 s2c0 = s[2] * c[0];
    const f32 c2c0 = c[2] * c[0];
    const f32 c1w = c[1] * width;
    const f32 s0h = s[0] * height;
    const f32 a = fma(s1s0, c[2], -s2c0);
    const f32 b = fma(s1s0, s[2], c2c0);
    const f32 d = fma(s[2], s[0], s[1] * c2c0);
    const f32 e = fma(s2c0, s[1], -(s[0] * c[2]));
    const f32 columns[3][4] = {
        {c1w * c[2], a * height, d * width, pTranslation[0]},
        {c1w * s[2], b * height, e * width, pTranslation[1]},
        {radius * -2.0f * s[1], s0h * c[1], c1w * c[0], pTranslation[2]},
    };

    WriteTransformColumns(owner, pRows, columns);
}

void WriteActorTransformBlockScaled(ActorTransformBlock& owner, const f32 (*pRows)[4], const f32* pTranslation,
                                    const f32* pAngles, const f32* pScale) {
    const f32 sy2 = pScale[1] + pScale[1];
    const f32 sz2 = pScale[2] + pScale[2];
    f32 s[3], c[3];
    for (s32 k = 0; k < 3; ++k) nn::util::SinCos(&s[k], &c[k], pAngles[k]);

    const f32 s1s0 = s[1] * s[0];
    const f32 s2c0 = s[2] * c[0];
    const f32 c2c0 = c[2] * c[0];
    const f32 c1x = pScale[0] * (c[1] + c[1]);
    const f32 a = fma(s1s0, c[2], -s2c0);
    const f32 b = fma(s1s0, s[2], c2c0);
    const f32 d = fma(s[2], s[0], s[1] * c2c0);
    const f32 e = fma(s2c0, s[1], -(s[0] * c[2]));
    const f32 columns[3][4] = {
        {c1x * c[2], a * sy2, d * sz2, pTranslation[0]},
        {c1x * s[2], b * sy2, e * sz2, pTranslation[1]},
        {pScale[0] * -2.0f * s[1], s[0] * c[1] * sy2, c[0] * c[1] * sz2, pTranslation[2]},
    };
    WriteTransformColumns(owner, pRows, columns);
}

}  // namespace game
