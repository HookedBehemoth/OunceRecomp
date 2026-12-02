// A graphics volume's settings, read from its parameters.
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Env.h"
#include "nn/types.h"

namespace gsys {

extern const agl::utl::ParameterTypeId VolumeParamTypeId;       // (the engine's id object g_84cab918 names)
extern const agl::utl::ParameterTypeId VolumeRangeParamTypeId;  // (g_84cab938)

/// A volume's light parameters with a range (the own byte of a value: a set bit 0).
struct VolumeRangeParam : agl::utl::ParameterObjHeader {
    u8 reserved28[0x4c] = {};
    f32 rangeStart = 0.0f;     // +0x74
    f32 rangeEnd = 0.0f;       // +0x78
    u8 ownRangeEnd = 0;        // +0x7c
    u8 ownRangeStart = 0;      // +0x7d
};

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
    u8 reserved00[0x40] = {};
    f32 rangeStart = 0.0f;   // +0x40
    f32 rangeEnd = 0.0f;     // +0x44

    /// The values without the range (f_80b02db0, not ported)
    void ReadBase(const void* pParam);
    void ReadWithRange(const VolumeRangeParam& param);
    void ReadWithoutRange(const void* pParam);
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
static_assert(NN_OFFSETOF(GraphicsVolume, pSource) == 0x110);
static_assert(NN_OFFSETOF(GraphicsVolume, light) == 0x128);
static_assert(NN_OFFSETOF(GraphicsVolume, lightKind) == 0x1a0);
static_assert(NN_OFFSETOF(GraphicsVolume, useSecondLight) == 0x1e2);
static_assert(NN_OFFSETOF(GraphicsVolume, flags) == 0x1f8);

}  // namespace gsys
