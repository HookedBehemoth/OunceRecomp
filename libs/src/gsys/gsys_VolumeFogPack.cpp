#include <algorithm>
#include <iterator>

#include "gsys/gsys_VolumeFog.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"

namespace gsys {

namespace {

// A density's scale
f32 ToScale(f32 density) {
    return nn::util::math::pow(10.0f, -density);
}

nn::util::Float4 Scale(f32 x, f32 y, f32 z, f32 scale) {
    return {x * scale, y * scale, z * scale, 0.0f};
}

f32 OneMinus(f32 value) {
    return 1.0f - nn::util::Clamp(value, 0.0f, 1.0f);
}

}  // namespace

void PackVolumeFogSet(const EnvFogRecord& record, VolumeFogSetBlock* pBlock) {
    u32 flags = record.unk00[0] | record.unk00[1] << 1 | record.unk00[2] << 2 | record.unk00[3] << 3;
    flags &= 0xf;
    if ((record.enableHeightDecreasingDensity & 1) != 0) flags |= 1u << 4;
    if (record.useHeightMap != 0) flags |= 1u << 5;
    flags |= record.unk06 << 6;
    pBlock->flags = flags;
    for (u32& word : pBlock->reserved04) word = 0;

    pBlock->mieAnisotropy = nn::util::Clamp(record.mieAnisotropy, -0.99f, 0.99f);
    pBlock->rayleighScale = ToScale(record.rayleighDensity);
    pBlock->heightFalloff = record.heightAndNoise.x;
    pBlock->heightYOffset = record.heightAndNoise.y;

    const nn::util::Float4& emission = record.emissionColor;
    pBlock->emission = Scale(emission.x, emission.y, emission.z, ToScale(record.emissionDensity));
    pBlock->color = Scale(record.color.x, record.color.y, record.color.z, ToScale(record.colorDensity));
    const nn::util::Float4& mulColor = record.mulColor;
    pBlock->mulColor = Scale(OneMinus(mulColor.x), OneMinus(mulColor.y), OneMinus(mulColor.z),
                             ToScale(record.mulColorDensity));

    pBlock->nearDensity = record.nearDensity;
    pBlock->nearFadeStart = record.nearFadeStart;
    pBlock->nearFadeEnd = record.nearFadeEnd;
    pBlock->noiseStrength = record.heightAndNoise.z;
    pBlock->farDensity = record.farDensity;
    pBlock->farFadeStart = record.farFadeStart;
    pBlock->farFadeEnd = record.farFadeEnd;
    pBlock->unk6c = record.unk70;
}

void PackVolumeFogRecord(const VolumeFogRecord& record, VolumeFogRecordBlock* pBlock) {
    pBlock->flags = record.usesNoise[0] | record.usesNoise[1] << 1 | record.unk72 << 2;
    pBlock->unk04 = record.unk64;
    pBlock->reserved08 = 0;
    std::copy(std::begin(record.matrix), std::end(record.matrix), pBlock->matrix);
    std::copy(std::begin(record.inverseMatrix), std::end(record.inverseMatrix), pBlock->inverseMatrix);
    pBlock->unk70 = nn::util::math::pow(record.unk60, 1.0f / 3.0f);
    pBlock->unk74 = record.unk68;
    pBlock->windScale = record.windScale;
    pBlock->unk7c = record.unk6c;

    if ((record.usesNoise[0] & 1) != 0 || (record.usesNoise[1] & 1) != 0) {
        for (s32 i = 0; i < VolumeFogRecord::NoiseCount; ++i) {
            const VolumeFogNoise& noise = record.noises[i];
            pBlock->noises[i].scaleStrength = {noise.scale.x, noise.scale.y, noise.scale.z, noise.strength};
            pBlock->noises[i].velocityCutoff = {noise.velocity.x, noise.velocity.y, noise.velocity.z, noise.cutoff};
        }
    }
    for (s32 i = 0; i < VolumeFogRecord::SetCount; ++i) PackVolumeFogSet(record.sets[i], &pBlock->sets[i]);
}

}  // namespace gsys
