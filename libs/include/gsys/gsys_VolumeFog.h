// The volume fog's records, as the engine keeps them and as the shaders read them.
#pragma once

#include "gsys/gsys_Env.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

/// A fog set for the shaders
struct VolumeFogSetBlock {
    u32 flags = 0;                   // +0x00: bits 0 to 6: the record's unk00 to unk06
    u32 reserved04[3] = {};
    f32 unk10 = 0.0f;                // +0x10: the record's unk30, -0.99 to 0.99
    f32 unk14 = 0.0f;                // +0x14: 10^-unk34
    f32 unk18 = 0.0f;                // +0x18: unk4c
    f32 unk1c = 0.0f;                // +0x1c
    nn::util::Float4 unk20{};        // +0x20: unk0c times its density
    nn::util::Float4 color{};        // +0x30: times its density
    nn::util::Float4 mulColor{};     // +0x40: 1 - mulColor, times its density
    f32 unk50 = 0.0f;                // +0x50: unk58
    f32 unk54 = 0.0f;                // +0x54: unk5c
    f32 unk58 = 0.0f;                // +0x58: unk60
    f32 unk5c = 0.0f;                // +0x5c: unk4c.z
    f32 unk60 = 0.0f;                // +0x60: unk64
    f32 unk64 = 0.0f;                // +0x64: unk68
    f32 unk68 = 0.0f;                // +0x68: unk6c
    f32 unk6c = 0.0f;                // +0x6c: unk70
};
static_assert(NN_OFFSETOF(VolumeFogSetBlock, color) == 0x30);
static_assert(NN_OFFSETOF(VolumeFogSetBlock, unk5c) == 0x5c);
static_assert(sizeof(VolumeFogSetBlock) == 0x70);

struct VolumeFogNoiseBlock {
    nn::util::Float4 unk00{};              // the noise's unk00, unk18
    nn::util::Float4 unk10{};              // unk0c, unk1c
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
    f32 unk78 = 0.0f;                      // +0x78: unkb4
    f32 unk7c = 0.0f;                      // +0x7c: unk6c
    VolumeFogNoiseBlock noises[VolumeFogRecord::NoiseCount];   // +0x80: not written without a noise
    VolumeFogSetBlock sets[VolumeFogRecord::SetCount];         // +0xc0
};
static_assert(NN_OFFSETOF(VolumeFogRecordBlock, unk70) == 0x70);
static_assert(NN_OFFSETOF(VolumeFogRecordBlock, sets) == 0xc0);
static_assert(sizeof(VolumeFogRecordBlock) == 0x1a0);

/// The fog's scene context, whole
struct VolumeFogSceneContext : EnvVolumeFogContext {
    nn::util::Float4 unk200{};                  // +0x200: EnvVolumeFog::unk1168, unk116c, unk1170, 0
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

/// The engine globals the update reads
struct VolumeFogGlobals {
    const EnvPlayer* pPlayer = nullptr;                      // *[g_84c9e740]: its scene
    const FrameTimerGlobals* pFrameTimer = nullptr;
    const VfxGsysState* pVfxGsys = nullptr;                  // *[g_84c9e870]: the wind
    const VolumeFogModeSource* pModeSource = nullptr;        // *[g_84ca2e00]
    const VolumeFogHistorySource* pHistorySource = nullptr;  // *[g_84eb7648]
};

/// volume_fog_update: the fog's areas, its scene context and the context's uniform block
void UpdateVolumeFog(EnvVolumeFog& fog, const RmModelScene& modelScene, const EnvView& view,
                     const VolumeFogGlobals& globals);

/// volume_fog_set_pack
void PackVolumeFogSet(const EnvFogRecord& record, VolumeFogSetBlock* pBlock);
/// volume_fog_record_pack
void PackVolumeFogRecord(const VolumeFogRecord& record, VolumeFogRecordBlock* pBlock);

}  // namespace gsys
