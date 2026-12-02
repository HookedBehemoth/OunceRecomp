// A graphics volume's settings, read from its parameters.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/types.h"

namespace gsys {

extern const agl::utl::ParameterTypeId VolumeParamTypeId;       // (the engine's id object g_84cab918 names)
extern const agl::utl::ParameterTypeId VolumeRangeParamTypeId;  // (g_84cab938)

extern const agl::utl::ParameterTypeId VolumeLightParamTypeId;  // (g_84cab950)

/// A volume's light parameters (the own byte of a value: a set bit 0).
struct VolumeLightParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x10] = {};
    f32 ratio = 0.0f;          // +0x38
    f32 innerAngle = 0.0f;     // +0x3c: in degrees
    f32 outerAngle = 0.0f;     // +0x40
    f32 unk44 = 0.0f;          // +0x44: the b values are taken with useB
    f32 unk44b = 0.0f;         // +0x48
    f32 unk4c = 0.0f;          // +0x4c
    f32 unk50 = 0.0f;          // +0x50
    f32 unk54 = 0.0f;          // +0x54
    f32 unk54b = 0.0f;         // +0x58
    f32 unk5c = 0.0f;          // +0x5c
    f32 unk5cb = 0.0f;         // +0x60
    u8 reserved64 = 0;
    u8 useB = 0;               // +0x65
    u8 reserved66 = 0;
    u8 ownUseB = 0;            // +0x67
    u8 ownInnerAngle = 0;      // +0x68
    u8 ownOuterAngle = 0;      // +0x69
    u8 ownUnk44 = 0;           // +0x6a
    u8 ownUnk54 = 0;           // +0x6b
    u8 ownUnk5c = 0;           // +0x6c
    u8 ownUnk44b = 0;          // +0x6d
    u8 ownUnk54b = 0;          // +0x6e
    u8 ownUnk5cb = 0;          // +0x6f
    u8 ownUnk4c = 0;           // +0x70
    u8 ownUnk50 = 0;           // +0x71
    u8 ownRatio = 0;           // +0x72
    u8 reserved73 = 0;
};
static_assert(NN_OFFSETOF(VolumeLightParam, useB) == 0x65);
static_assert(NN_OFFSETOF(VolumeLightParam, ownRatio) == 0x72);
static_assert(sizeof(VolumeLightParam) == 0x78);

/// The same with a range
struct VolumeRangeParam : VolumeLightParam {
    f32 rangeStart = 0.0f;     // +0x74
    f32 rangeEnd = 0.0f;       // +0x78
    u8 ownRangeEnd = 0;        // +0x7c
    u8 ownRangeStart = 0;      // +0x7d
};
static_assert(NN_OFFSETOF(VolumeRangeParam, rangeStart) == 0x74);
static_assert(NN_OFFSETOF(VolumeRangeParam, ownRangeStart) == 0x7d);

/// A volume's parameters.
struct VolumeParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x150] = {};
    const void* pSecondLight = nullptr;             // +0x178: with or without a range
    const VolumeRangeParam* pFirstLight = nullptr;  // +0x180
    u8 reserved188[4] = {};
    f32 unk18c = 0.0f;                              // +0x18c
    f32 unk190 = 0.0f;                              // +0x190
    u8 reserved194[0x1d] = {};
    u8 ownFirstLight = 0;                           // +0x1b1
    u8 reserved1b2[2] = {};
    u8 ownUnk18c = 0;                               // +0x1b4
    u8 ownUnk190 = 0;                               // +0x1b5
    u8 reserved1b6[3] = {};
    u8 ownSecondLight = 0;                          // +0x1b9
};

/// Numbers by the hash of their name, in a table with open addressing.
struct VolumeFlagMap {
    struct Slot {
        u32 nameHash = 0;   // 0: free
        u32 value = 0;
    };

    u8 reserved00[0xb0] = {};
    const Slot* pSlots = nullptr;   // +0xb0
    u8 reservedb8[4] = {};
    u32 slotCount = 0;              // +0xbc

    /// The number's low byte, 0xff: none
    u8 Find(u32 nameHash) const;
};
static_assert(NN_OFFSETOF(VolumeFlagMap, slotCount) == 0xbc);

/// A volume's light
struct VolumeLight {
    u8 reserved00[8] = {};
    f32 unk08 = 0.0f;        // +0x08: the parameter's unk44 (or its b value, as the next two)
    f32 unk0c = 0.0f;        // +0x0c: unk54
    f32 unk10 = 0.0f;        // +0x10: unk5c
    f32 unk14 = 0.0f;        // +0x14: unk4c
    f32 unk18 = 0.0f;        // +0x18: unk50
    u32 innerAngle = 0;      // +0x1c: a full turn is 2^32
    u32 outerAngle = 0;      // +0x20
    u8 reserved24[4] = {};
    u8 useB = 0;             // +0x28
    u8 reserved29[3] = {};
    u8 hasRatio = 0;         // +0x2c
    u8 reserved2d[3] = {};
    f32 ratio = 0.0f;        // +0x30: 0 to 1
    u8 reserved34[0xc] = {};
    f32 rangeStart = 0.0f;   // +0x40
    f32 rangeEnd = 0.0f;     // +0x44

    /// The values without the range (f_80b02db0). Angles in the wrong order and a ratio out of range change nothing.
    void ReadBase(const VolumeLightParam& param);
    void ReadWithRange(const VolumeRangeParam& param);
    void ReadWithoutRange(const VolumeLightParam& param);
};

/// A graphics volume.
struct GraphicsVolume {
    static constexpr s32 FlagCount = 8;

    u8 reserved000[0x30] = {};
    const VolumeFlagMap* pFlagMap = nullptr;         // +0x30: null: no flags
    u8 reserved038[0xd8] = {};
    GameBancParamResource* pSource = nullptr;        // +0x110
    u8 reserved118[0x10] = {};
    VolumeLight light;                               // +0x128
    u8 reserved170[0x30] = {};
    u32 lightKind = 0;                               // +0x1a0: 1: the first light, 2: the second
    u8 reserved1a4[4] = {};
    f32 unk1a8 = 0.0f;                               // +0x1a8
    f32 unk1ac = 0.0f;                               // +0x1ac
    u8 reserved1b0[0x32] = {};
    u8 useSecondLight = 0;                           // +0x1e2: 1
    u8 reserved1e3[5] = {};
    GameBancParamResource* pResource = nullptr;      // +0x1e8: the parameters in use
    u8 reserved1f0[8] = {};
    u8 flags[FlagCount] = {};                        // +0x1f8: numbers from the map, 0xff: none

    /// Reads everything again (gfx_volume_flags_read).
    void ReadParams(ResourceReleaseQueue* pReleaseQueue);

private:
    void ReadLight();
};
static_assert(NN_OFFSETOF(VolumeLight, hasRatio) == 0x2c);
static_assert(NN_OFFSETOF(VolumeLight, rangeStart) == 0x40);
static_assert(NN_OFFSETOF(GraphicsVolume, pSource) == 0x110);
static_assert(NN_OFFSETOF(GraphicsVolume, light) == 0x128);
static_assert(NN_OFFSETOF(GraphicsVolume, lightKind) == 0x1a0);
static_assert(NN_OFFSETOF(GraphicsVolume, useSecondLight) == 0x1e2);
static_assert(NN_OFFSETOF(GraphicsVolume, flags) == 0x1f8);

}  // namespace gsys
