// The volume fog's records, as the engine keeps them and as the shaders read them.
#pragma once

#include "gsys/gsys_Env.h"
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

/// A noise of a fog record
struct VolumeFogNoise {
    nn::util::Float3 unk00{};
    nn::util::Float3 unk0c{};
    f32 unk18 = 0.0f;
    f32 unk1c = 0.0f;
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
    f32 unkb4 = 0.0f;                      // +0xb4
    EnvFogRecord sets[SetCount];           // +0xb8
};
static_assert(NN_OFFSETOF(VolumeFogRecord, unk60) == 0x60);
static_assert(NN_OFFSETOF(VolumeFogRecord, noises) == 0x74);
static_assert(NN_OFFSETOF(VolumeFogRecord, sets) == 0xb8);
static_assert(sizeof(VolumeFogRecord) == 0x1a0);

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

/// volume_fog_set_pack
void PackVolumeFogSet(const EnvFogRecord& record, VolumeFogSetBlock* pBlock);
/// volume_fog_record_pack
void PackVolumeFogRecord(const VolumeFogRecord& record, VolumeFogRecordBlock* pBlock);

}  // namespace gsys
