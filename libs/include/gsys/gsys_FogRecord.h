// The fog's records, as the engine keeps them.
#pragma once

#include <initializer_list>

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// A fog record (0x74 bytes): the volume fog's five fog sets.
struct EnvFogRecord {
    u8 unk00[4] = {};                // +0x0: 1, 1, 1, 1
    u8 unk04 = 0;                    // +0x4
    u8 unk05 = 0;                    // +0x5
    u8 unk06 = 0;                    // +0x6
    u8 unk07 = 0;                    // +0x7: never written (the engine copies its stack's byte)
    f32 unk0cDensity = 0.0f;         // +0x8: 7 - 8a of unk0c
    nn::util::Float4 unk0c{};        // +0xc: WaterFogParam unk4c
    f32 colorDensity = 0.0f;         // +0x1c: 7 - 8a of color
    nn::util::Float4 color{};        // +0x20
    f32 unk30 = 0.0f;                // +0x30: WaterFogParam unk6c
    f32 unk34 = 0.0f;                // +0x34
    f32 mulColorDensity = 0.0f;      // +0x38: 7 - 8a of mulColor
    nn::util::Float4 mulColor{};     // +0x3c
    nn::util::Float3 unk4c{};        // +0x4c
    f32 unk58 = 0.0f;                // +0x58: WaterFogParam unk80
    f32 unk5c = 0.0f;                // +0x5c: unk88
    f32 unk60 = 0.0f;                // +0x60: unk84
    f32 unk64 = 0.0f;                // +0x64: unk5c
    f32 unk68 = 0.0f;                // +0x68: unk64
    f32 unk6c = 0.0f;                // +0x6c: unk60
    f32 unk70 = 0.0f;                // +0x70

    void SetDefaults() {
        unk00[0] = 1;
        unk00[1] = 1;
        unk00[2] = 1;
        unk00[3] = 1;
        unk04 = 1;
        unk05 = 0;
        unk06 = 0;
        unk0cDensity = 7.0f;
        unk0c = {1.0f, 1.0f, 1.0f, 1.0f};
        colorDensity = 7.0f;
        color = {1.0f, 1.0f, 1.0f, 1.0f};
        unk30 = 0.4f;
        unk34 = 7.0f;
        mulColorDensity = 7.0f;
        mulColor = {0.0f, 0.0f, 0.0f, 1.0f};
        unk4c = {0.5f, 100.0f, 0.0f};
        unk58 = 1.0f;
        unk5c = 3.0f;
        unk60 = 4.0f;
        unk64 = 1.0f;
        unk68 = 30.0f;
        unk6c = 100.0f;
        unk70 = 1.0f;
    }
};
static_assert(NN_OFFSETOF(EnvFogRecord, unk0cDensity) == 0x8);
static_assert(NN_OFFSETOF(EnvFogRecord, colorDensity) == 0x1c);
static_assert(NN_OFFSETOF(EnvFogRecord, mulColor) == 0x3c);
static_assert(NN_OFFSETOF(EnvFogRecord, unk58) == 0x58);
static_assert(sizeof(EnvFogRecord) == 0x74);

/// A noise of a fog record
struct VolumeFogNoise {
    nn::util::Float3 unk00{};   // the scale
    nn::util::Float3 unk0c{};   // the velocity
    f32 unk18 = 0.0f;           // the strength
    f32 unk1c = 0.0f;           // the cutoff
};
static_assert(sizeof(VolumeFogNoise) == 0x20);

/// The whole scene's fog, or a fog area's
struct VolumeFogRecord {
    static constexpr s32 NoiseCount = 2;
    static constexpr s32 SetCount = 2;

    nn::util::Float4 matrix[3]{};          // +0x00: rows; w: the translation
    nn::util::Float4 inverseMatrix[3]{};   // +0x30
    f32 unk60 = 0.0f;                      // +0x60
    u32 unk64 = 0;                         // +0x64
    f32 unk68 = 0.0f;                      // +0x68
    f32 unk6c = 0.0f;                      // +0x6c
    u8 usesNoise[NoiseCount] = {};         // +0x70
    u8 unk72 = 0;                          // +0x72
    u8 reserved73 = 0;
    VolumeFogNoise noises[NoiseCount];     // +0x74
    f32 windScale = 0.0f;                  // +0xb4
    EnvFogRecord sets[SetCount];           // +0xb8

    /// No noise, the whole scene
    void SetDefaults() {
        for (auto* pRows : {matrix, inverseMatrix}) {
            pRows[0] = {1.0f, 0.0f, 0.0f, 0.0f};
            pRows[1] = {0.0f, 1.0f, 0.0f, 0.0f};
            pRows[2] = {0.0f, 0.0f, 1.0f, 0.0f};
        }
        unk60 = 0.0f;
        unk64 = 0;
        unk68 = 0.0f;
        unk6c = 1.0f;
        usesNoise[0] = 0;
        usesNoise[1] = 0;
        unk72 = 0;
        noises[0] = {{0.1f, 0.1f, 0.1f}, {0.0f, 0.0f, 0.0f}, 1.0f, 0.5f};
        noises[1] = {{0.1f, 0.1f, 0.1f}, {0.0f, 0.0f, 0.0f}, 0.0f, 0.5f};
        windScale = 1.0f;
        for (EnvFogRecord& set : sets) set.SetDefaults();
    }
};
static_assert(NN_OFFSETOF(VolumeFogRecord, unk60) == 0x60);
static_assert(NN_OFFSETOF(VolumeFogRecord, noises) == 0x74);
static_assert(NN_OFFSETOF(VolumeFogRecord, sets) == 0xb8);
static_assert(sizeof(VolumeFogRecord) == 0x1a0);

}  // namespace gsys
