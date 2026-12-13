// The volume fog's records, as the engine keeps them and as the shaders read them.
#pragma once

#include "engine/engine_Boundary.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// A fog set for the shaders
struct VolumeFogSetBlock {
    u32 flags = 0;                       // +0x00: bits 0 to 6: the record's unk00, enableHeightDecreasingDensity,
                                         // useHeightMap and unk06
    u32 reserved04[3] = {};
    f32 mieAnisotropy = 0.0f;            // +0x10: -0.99 to 0.99
    f32 rayleighScale = 0.0f;            // +0x14: 10^-rayleighDensity
    f32 heightFalloff = 0.0f;            // +0x18
    f32 heightYOffset = 0.0f;            // +0x1c
    nn::util::Float4 emission{};         // +0x20: the emission colour times its density
    nn::util::Float4 color{};            // +0x30: times its density
    nn::util::Float4 mulColor{};         // +0x40: 1 - mulColor, times its density
    f32 nearDensity = 0.0f;              // +0x50
    f32 nearFadeStart = 0.0f;            // +0x54
    f32 nearFadeEnd = 0.0f;              // +0x58
    f32 noiseStrength = 0.0f;            // +0x5c
    f32 farDensity = 0.0f;               // +0x60
    f32 farFadeStart = 0.0f;             // +0x64
    f32 farFadeEnd = 0.0f;               // +0x68
    f32 unk6c = 0.0f;                    // +0x6c: the record's unk70
};
static_assert(NN_OFFSETOF(VolumeFogSetBlock, color) == 0x30);
static_assert(NN_OFFSETOF(VolumeFogSetBlock, noiseStrength) == 0x5c);
static_assert(sizeof(VolumeFogSetBlock) == 0x70);

struct VolumeFogNoiseBlock {
    nn::util::Float4 scaleStrength{};      // the noise's scale, then its strength
    nn::util::Float4 velocityCutoff{};     // its velocity, then its cutoff
};

/// A fog record for the shaders
struct VolumeFogRecordBlock {
    u32 flags = 0;                         // +0x00: bits 0, 1: usesNoise, bit 2: unk72
    u32 unk04 = 0;                         // +0x04: unk64
    u64 reserved08 = 0;
    nn::util::Float4 matrix[3]{};          // +0x10
    nn::util::Float4 inverseMatrix[3]{};   // +0x40
    f32 unk70 = 0.0f;                      // +0x70: the cube root of unk60
    f32 unk74 = 0.0f;                      // +0x74: unk68
    f32 windScale = 0.0f;                  // +0x78
    f32 unk7c = 0.0f;                      // +0x7c: unk6c
    VolumeFogNoiseBlock noises[VolumeFogRecord::NoiseCount];   // +0x80: not written without a noise
    VolumeFogSetBlock sets[VolumeFogRecord::SetCount];         // +0xc0
};
static_assert(NN_OFFSETOF(VolumeFogRecordBlock, unk70) == 0x70);
static_assert(NN_OFFSETOF(VolumeFogRecordBlock, sets) == 0xc0);
static_assert(sizeof(VolumeFogRecordBlock) == 0x1a0);

/// The fog's scene context, whole
struct VolumeFogSceneContext : EnvVolumeFogContext {
    nn::util::Float4 resScale{};                // +0x200: EnvVolumeFog::resScale, 0
    VolumeFogRecordBlock sceneRecord;           // +0x210
    VolumeFogSetBlock fogSets[5];               // +0x3b0
    VolumeFogRecordBlock areas[EnvVolumeFog::AreaCountMax];   // +0x5e0
};
static_assert(NN_OFFSETOF(VolumeFogSceneContext, sceneRecord) == 0x210);
static_assert(NN_OFFSETOF(VolumeFogSceneContext, areas) == 0x5e0);
static_assert(sizeof(VolumeFogSceneContext) == 0x39e0);

/// *[g_84ca2e00]
struct VolumeFogModeSource {
    u8 reserved00[0x20] = {};
    u32 mode = 0;                               // +0x20
};
static_assert(NN_OFFSETOF(VolumeFogModeSource, mode) == 0x20);

/// *[g_84eb7648]
struct VolumeFogHistorySource {
    static constexpr u8 Flag_NoHistory = 1u << 1;

    u8 reserved000[0x490] = {};
    u8 flags = 0;                               // +0x490
};
static_assert(NN_OFFSETOF(VolumeFogHistorySource, flags) == 0x490);

__attribute__((weak)) extern const VolumeFogModeSource* const s_pVolumeFogModeSource;
__attribute__((weak)) extern const VolumeFogHistorySource* const s_pVolumeFogHistorySource;

/// volume_fog_update: the fog's areas, its scene context and the context's uniform block
GUEST_REPLACE(volume_fog_update) void UpdateVolumeFog(EnvVolumeFog& fog, const RmModelScene& modelScene, const EnvView& view);

/// volume_fog_set_pack
void PackVolumeFogSet(const EnvFogRecord& record, VolumeFogSetBlock* pBlock);
/// volume_fog_record_pack
void PackVolumeFogRecord(const VolumeFogRecord& record, VolumeFogRecordBlock* pBlock);

}  // namespace gsys
